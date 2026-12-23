// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "FindPanel.h"
#include "UtilsJson.h"
#include "Async.h"
#include "FilePane.h"
#include "FindResults.h"
#include "Window.h"
#include "PreviewPane.h"
#include "ToolbarBuilder.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QToolButton>
#include <QCompleter>
#include <QAbstractItemView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringListModel>
#include <QTimer>

namespace {

QRegularExpression::PatternOptions reOptions(bool caseSensitive)
{
    return caseSensitive ? QRegularExpression::UseUnicodePropertiesOption
                         : QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption;
}

// The name patterns as regular expressions (an empty list: every name)
QList<QRegularExpression> namePatterns(const FindPanel::Options& o)
{
    QList<QRegularExpression> out;
    if (o.nameMode == FindPanel::NameRegex) {
        if (!o.names.isEmpty()) out << QRegularExpression(o.names, reOptions(o.caseSensitive));
        return out;
    }
    for (const QString& p : o.names.split(';', Qt::SkipEmptyParts)) {
        QString pat = p.trimmed();
        if (pat.isEmpty()) continue;
        if (!pat.contains('*') && !pat.contains('?')) pat = '*' + pat + '*';   // plain text: anywhere in the name
        out << QRegularExpression(QRegularExpression::wildcardToRegularExpression(pat, QRegularExpression::NonPathWildcardConversion),
                                  reOptions(o.caseSensitive));
    }
    return out;
}

// Finds the text in one line: plain (no regex), or a regular expression made from wildcards / given
struct TextMatcher {
    bool plain = true;
    QString text;
    Qt::CaseSensitivity cs = Qt::CaseInsensitive;
    QRegularExpression re;

    explicit TextMatcher(const FindPanel::Options& o)
        : plain(o.textMode == FindPanel::TextPlain), text(o.text),
          cs(o.caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive)
    {
        if (plain) return;
        QString pattern = o.text;
        if (o.textMode == FindPanel::TextWildcards) pattern = FindPanel::wildcardPattern(o.text);
        re = QRegularExpression(pattern, reOptions(o.caseSensitive));
    }
    int find(const QString& line) const   // the position of the match, or -1
    {
        if (plain) return line.indexOf(text, 0, cs);
        const QRegularExpressionMatch m = re.match(line);
        return m.hasMatch() ? int(m.capturedStart()) : -1;
    }
};

// What the result list shows of a matching line: around the match, control characters as blanks
QString snippet(const QString& line, int at)
{
    const int from = qMax(0, at - 60);
    QString s = line.mid(from, 200);
    for (QChar& c : s) if (c.unicode() < 32 || c == QChar(0x7f)) c = ' ';
    s = s.trimmed();
    if (from > 0) s.prepend(QStringLiteral("…"));
    if (from + 200 < line.size()) s.append(QStringLiteral("…"));
    return s;
}

QString decodeLine(const QByteArray& raw)
{
    QStringDecoder utf8(QStringConverter::Utf8);
    QString s = utf8(raw);
    if (utf8.hasError()) s = QString::fromLocal8Bit(raw);   // not UTF-8: the system's 8-bit encoding
    while (s.endsWith('\n') || s.endsWith('\r')) s.chop(1);
    return s;
}

// The first matching line of a file (0 = none); false if cancelled
bool findInFile(const QString& path, const TextMatcher& m, const std::function<bool()>& cancelled,
                int* lineNo, QString* lineText)
{
    *lineNo = 0;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return true;
    const QByteArray head = f.peek(2);
    int n = 0;
    auto test = [&](const QString& line) {
        ++n;
        const int at = m.find(line);
        if (at < 0) return false;
        *lineNo = n;
        *lineText = snippet(line, at);
        return true;
    };
    if (head == QByteArray("\xff\xfe", 2) || head == QByteArray("\xfe\xff", 2)) {   // UTF-16 (with its BOM)
        const QByteArray all = f.read(qint64(64) << 20);
        QStringDecoder dec(head.at(0) == '\xff' ? QStringConverter::Utf16LE : QStringConverter::Utf16BE);
        const QString text = dec(all);
        for (QStringView line : QStringView(text).split('\n')) {
            if ((n & 4095) == 0 && cancelled()) return false;
            QString l = line.toString();
            if (l.endsWith('\r')) l.chop(1);
            if (test(l)) return true;
        }
        return true;
    }
    while (!f.atEnd()) {
        if ((n & 4095) == 0 && cancelled()) return false;
        if (test(decodeLine(f.readLine(1 << 20)))) return true;   // very long lines: in 1 MB parts
    }
    return true;
}

} // namespace

QString FindPanel::check(const Options& o)
{
    if (o.nameMode == NameRegex && !o.names.isEmpty()) {
        const QRegularExpression re(o.names);
        if (!re.isValid()) return tr("Name: %1").arg(re.errorString());
    }
    if (o.textMode == TextRegex && !o.text.isEmpty()) {
        const QRegularExpression re(o.text);
        if (!re.isValid()) return tr("Containing: %1").arg(re.errorString());
    }
    return {};
}

void FindPanel::search(const Options& o, const std::function<void(const Hit&)>& found,
                       const std::function<bool()>& cancelled)
{
    if (!check(o).isEmpty()) return;
    const QList<QRegularExpression> names = namePatterns(o);
    const TextMatcher matcher(o);
    // one item: tested by name, then (files) by content
    auto test = [&](const QString& path, const QFileInfo& fi) {
        bool hit = names.isEmpty();
        for (const QRegularExpression& r : names) hit = hit || r.match(fi.fileName()).hasMatch();
        if (!hit) return true;
        Hit h;
        h.path = path;
        if (!o.text.isEmpty()) {
            if (fi.isDir()) return true;
            if (!findInFile(path, matcher, cancelled, &h.line, &h.lineText)) return false;
            if (h.line == 0) return true;
        }
        found(h);
        return true;
    };
    int n = 0;
    if (!o.within.isEmpty()) {   // Refine: the earlier results only
        for (const QString& path : o.within) {
            if ((++n & 63) == 0 && cancelled()) return;
            const QFileInfo fi(path);
            if (!fi.exists()) continue;
            if (!test(path, fi)) return;
        }
        return;
    }
    QDirIterator it(o.folder, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                    o.subfolders ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags);
    while (it.hasNext()) {
        if ((++n & 255) == 0 && cancelled()) return;
        const QString path = it.next();
        if (!test(path, it.fileInfo())) return;
    }
}

FindPanel::FindPanel(Window* window, QWidget* parent)
    : QWidget(parent), m_window(window)
{
    setObjectName("findPanel");
    auto* grid = new QGridLayout(this);
    grid->setContentsMargins(4, 4, 4, 4);

    m_names = new QLineEdit(this);
    m_names->setObjectName("findNames");
    m_names->setClearButtonEnabled(true);
    m_nameMode = new QComboBox(this);
    m_nameMode->setObjectName("findNameMode");
    m_nameMode->addItem(tr("Wildcards"), NameWildcards);
    m_nameMode->addItem(tr("Regular expression"), NameRegex);
    m_text = new QLineEdit(this);
    m_text->setObjectName("findText");
    m_text->setClearButtonEnabled(true);
    m_textMode = new QComboBox(this);
    m_textMode->setObjectName("findTextMode");
    m_textMode->addItem(tr("Text"), TextPlain);
    m_textMode->addItem(tr("Wildcards"), TextWildcards);
    m_textMode->addItem(tr("Regular expression"), TextRegex);
    m_folder = new QLineEdit(this);
    m_folder->setObjectName("findFolder");
    auto* browse = new QToolButton(this);
    browse->setObjectName("findBrowse");
    browse->setText(QStringLiteral("..."));
    browse->setToolTip(tr("Choose the folder"));
    m_keep = new QCheckBox(tr("Keep"), this);
    m_keep->setObjectName("findKeepFolder");
    m_keep->setToolTip(tr("Keep this folder. Off: the folder follows the folder shown in the window"));
    m_sub = new QCheckBox(tr("Subfolders"), this);
    m_sub->setObjectName("findSub");
    m_sub->setChecked(true);
    m_case = new QCheckBox(tr("Match case"), this);
    m_case->setObjectName("findCase");
    m_toPreview = new QCheckBox(tr("To preview"), this);
    m_toPreview->setObjectName("findToPreview");
    m_toPreview->setChecked(true);
    m_toPreview->setToolTip(tr("Copy the text to the find bar of the preview pane: the matches are marked in every file previewed"));
    m_startBtn = new QPushButton(tr("Find"), this);
    m_startBtn->setObjectName("findStart");
    m_startBtn->setToolTip(tr("Search the folder; the hits are shown in a find-results tab"));
    m_refineBtn = new QPushButton(tr("Refine"), this);
    m_refineBtn->setObjectName("findRefine");
    m_refineBtn->setToolTip(tr("Search the find results shown again, with what is entered now"));

    auto updateHints = [this] {
        m_names->setPlaceholderText(m_nameMode->currentData().toInt() == NameRegex
                                        ? tr("e.g. ^report_\\d+\\.pdf$  (empty = every name)")
                                        : tr("e.g. *.txt;report*  (empty = every name)"));
        const int t = m_textMode->currentData().toInt();
        m_text->setPlaceholderText(t == TextRegex ? tr("optional, e.g. TODO|FIXME")
                                   : t == TextWildcards ? tr("optional, e.g. error * not found")
                                                        : tr("optional: only files containing this text"));
    };
    updateHints();
    connect(m_nameMode, &QComboBox::currentIndexChanged, this, updateHints);
    connect(m_textMode, &QComboBox::currentIndexChanged, this, updateHints);

    // Name and Containing above, the folder in a row of its own over the whole width: long paths fit
    grid->addWidget(new QLabel(tr("Name:"), this), 0, 0);
    grid->addWidget(m_names, 0, 1);
    grid->addWidget(m_nameMode, 0, 2);
    grid->addWidget(m_startBtn, 0, 3);
    grid->addWidget(new QLabel(tr("Containing:"), this), 1, 0);
    grid->addWidget(m_text, 1, 1);
    auto* textOpts = new QHBoxLayout;
    textOpts->addWidget(m_textMode, 1);
    textOpts->addWidget(m_case);
    textOpts->addWidget(m_toPreview);
    grid->addLayout(textOpts, 1, 2);
    grid->addWidget(m_refineBtn, 1, 3);
    grid->addWidget(new QLabel(tr("Look in:"), this), 2, 0);
    auto* folderRow = new QHBoxLayout;
    folderRow->addWidget(m_folder, 1);
    folderRow->addWidget(browse);
    folderRow->addWidget(m_keep);
    folderRow->addWidget(m_sub);
    grid->addLayout(folderRow, 2, 1, 1, 2);
    grid->setColumnStretch(1, 1);
    m_status = new QLabel(this);
    m_status->setObjectName("findStatus");
    m_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    grid->addWidget(m_status, 3, 0, 1, 4);
    grid->setRowStretch(4, 1);

    for (QLineEdit* e : {m_names, m_text, m_folder}) connect(e, &QLineEdit::returnPressed, this, &FindPanel::start);
    connect(m_startBtn, &QPushButton::clicked, this, [this] { m_running ? stop() : start(); });
    connect(m_refineBtn, &QPushButton::clicked, this, &FindPanel::refine);
    connect(browse, &QToolButton::clicked, this, &FindPanel::chooseFolder);
    setTabOrder(m_names, m_text);
    setTabOrder(m_text, m_folder);

    // what was entered last time (find.json), and the searches before as completions
    for (QLineEdit* e : {m_names, m_text, m_folder}) {
        auto* c = new QCompleter(new QStringListModel(e), e);
        c->setCaseSensitivity(Qt::CaseInsensitive);
        c->setFilterMode(Qt::MatchContains);
        e->setCompleter(c);
        e->installEventFilter(this);
    }
    m_saveTimer = new QTimer(this);
    m_saveTimer->setSingleShot(true);
    m_saveTimer->setInterval(800);
    connect(m_saveTimer, &QTimer::timeout, this, &FindPanel::saveState);
    for (QLineEdit* e : {m_names, m_text, m_folder}) connect(e, &QLineEdit::textChanged, this, &FindPanel::scheduleSave);
    for (QComboBox* c : {m_nameMode, m_textMode}) connect(c, &QComboBox::currentIndexChanged, this, &FindPanel::scheduleSave);
    for (QCheckBox* c : {m_sub, m_case, m_keep, m_toPreview}) connect(c, &QCheckBox::toggled, this, &FindPanel::scheduleSave);
    connect(m_keep, &QCheckBox::toggled, this, &FindPanel::keepFolderToggled);
    loadState();
    updateButtons();
}

FindPanel::~FindPanel()
{
    stop();
    if (m_saveTimer && m_saveTimer->isActive()) saveState();   // the last edits
}

void FindPanel::setFolder(const QString& folder)
{
    m_folder->setText(QDir::toNativeSeparators(folder));
    m_folder->setCursorPosition(0);   // left aligned: the start of a long path is shown, not its end
}
// Containing with wildcards: * = any text, ? = one character, within the line
QString FindPanel::wildcardPattern(const QString& text)
{
    QString pattern;
    for (const QChar c : text)
        pattern += c == '*' ? QStringLiteral(".*") : c == '?' ? QStringLiteral(".") : QRegularExpression::escape(QString(c));
    return pattern;
}

QString FindPanel::folder() const { return QDir::fromNativeSeparators(m_folder->text().trimmed()); }
bool FindPanel::keepFolder() const { return m_keep->isChecked(); }
void FindPanel::setKeepFolder(bool on) { m_keep->setChecked(on); }

void FindPanel::setPattern(const QString& names, const QString& text)
{
    m_names->setText(names);
    m_text->setText(text);
}

void FindPanel::focusInput()
{
    updateButtons();
    m_names->setFocus(Qt::ShortcutFocusReason);
    m_names->selectAll();
}

void FindPanel::chooseFolder()
{
    const QString d = QFileDialog::getExistingDirectory(this, tr("Look in"), folder());
    if (!d.isEmpty()) setFolder(d);
}

void FindPanel::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Escape) {
        if (m_running) stop();
        else emit closeRequested();
        return;
    }
    QWidget::keyPressEvent(e);
}

QString FindPanel::refineBase() const
{
    if (m_window)
        if (FilePane* p = m_window->source(); p && p->isResults() && FindResults::exists(p->path())) return p->path();
    return FindResults::exists(m_url) ? m_url : QString();
}

void FindPanel::updateButtons()
{
    m_startBtn->setText(m_running ? tr("Stop") : tr("Find"));
    m_refineBtn->setEnabled(!m_running);   // with no results to refine it says so
}

void FindPanel::start() { run(false); }
void FindPanel::refine() { run(true); }

void FindPanel::run(bool refine)
{
    stop();
    Options o;
    o.folder = folder();
    o.names = m_names->text().trimmed();
    o.nameMode = NameMode(m_nameMode->currentData().toInt());
    o.text = m_text->text();
    o.textMode = TextMode(m_textMode->currentData().toInt());
    o.subfolders = m_sub->isChecked();
    o.caseSensitive = m_case->isChecked();
    const QString base = refine ? refineBase() : QString();
    if (refine) {
        if (base.isEmpty()) { m_status->setText(tr("No find results to refine")); return; }
        o.within = FindResults::paths(base);
        if (o.within.isEmpty()) { m_status->setText(tr("The find results are empty: nothing to refine")); return; }
        o.folder = FindResults::root(base);
    } else if (!QFileInfo(o.folder).isDir()) {
        m_status->setText(tr("Not a folder: %1").arg(m_folder->text()));
        return;
    }
    const QString problem = check(o);
    if (!problem.isEmpty()) { m_status->setText(tr("Invalid regular expression - %1").arg(problem)); return; }
    remember();
    if (m_window && m_window->preview() && m_toPreview->isChecked() && !o.text.isEmpty())   // the preview marks it too
        m_window->preview()->takeSearch(o.textMode == TextWildcards ? wildcardPattern(o.text) : o.text,
                                        o.textMode != TextPlain, o.caseSensitive);

    // what the tab is called: "*.txt "needle" in D:\Projects", or "... (refined)"
    QStringList what;
    if (!o.names.isEmpty()) what << o.names;
    if (!o.text.isEmpty()) what << QStringLiteral("\"%1\"").arg(o.text);
    if (what.isEmpty()) what << QStringLiteral("*");
    const QString title = refine ? tr("%1 in the results before").arg(what.join(' '))
                                 : tr("%1 in %2").arg(what.join(' '), QDir::toNativeSeparators(o.folder));
    const QString url = FindResults::create(title, o.folder);
    m_url = url;
    m_running = true;
    updateButtons();
    m_status->setText(tr("Searching..."));
    if (m_window) m_window->showResults(url);

    m_cancel = std::make_shared<std::atomic_bool>(false);
    auto cancel = m_cancel;
    QPointer<FindPanel> self(this);
    auto count = std::make_shared<std::atomic_int>(0);
    // hits arrive in batches, so a big folder does not flood the GUI thread
    Async::run(this, [o, cancel, url, count] {
        QList<Remote::Entry> batch;
        QElapsedTimer t;
        t.start();
        auto flush = [&] {
            if (batch.isEmpty()) return;
            *count += int(batch.size());
            QMetaObject::invokeMethod(qApp, [batch, url] { FindResults::append(url, batch); }, Qt::QueuedConnection);
            batch.clear();
        };
        search(o, [&](const Hit& h) {
            const Remote::Entry e = FindResults::entryFor(h.path, h.line ? QStringLiteral("%1: %2").arg(h.line).arg(h.lineText) : QString());
            if (!e.name.isEmpty()) batch << e;
            if (batch.size() >= 200 || t.elapsed() > 300) { flush(); t.restart(); }
        }, [cancel] { return cancel->load(); });
        flush();
        return cancel->load();
    }, [self, cancel, url, count](bool cancelled) {
        // queued after the last batch: the results are complete here
        QMetaObject::invokeMethod(qApp, [self, cancel, url, count, cancelled] {
            FindResults::setFinished(url, true);
            if (!self || cancel != self->m_cancel) return;   // a newer search has started meanwhile
            self->m_running = false;
            self->updateButtons();
            const int n = count->load();
            self->m_status->setText(cancelled ? tr("Stopped: %n found", nullptr, n) : tr("%n found", nullptr, n));
        }, Qt::QueuedConnection);
    });
}

void FindPanel::stop()
{
    if (m_cancel) m_cancel->store(true);
}

QStringList FindPanel::results() const { return FindResults::paths(m_url); }

// ------------------------------------------------------------------ what was entered (find.json)

QString FindPanel::stateFile() { return ToolbarBuilder::configDir() + QStringLiteral("/find.json"); }

static const int kHistory = 20;

static QString nameModeKey(int m) { return m == FindPanel::NameRegex ? QStringLiteral("regex") : QStringLiteral("wildcards"); }
static QString textModeKey(int m)
{
    return m == FindPanel::TextRegex ? QStringLiteral("regex") : m == FindPanel::TextWildcards ? QStringLiteral("wildcards")
                                                                                                : QStringLiteral("text");
}

static void setModel(QLineEdit* e, const QStringList& items)
{
    if (auto* m = qobject_cast<QStringListModel*>(e->completer() ? e->completer()->model() : nullptr)) m->setStringList(items);
}

void FindPanel::scheduleSave()
{
    if (!m_loadingState && m_saveTimer) m_saveTimer->start();
}

void FindPanel::remember()
{
    auto push = [](QStringList& list, const QString& v) {
        const QString t = v.trimmed();
        if (t.isEmpty()) return;
        list.removeAll(t);
        list.prepend(t);
        while (list.size() > kHistory) list.removeLast();
    };
    push(m_nameHistory, m_names->text());
    push(m_textHistory, m_text->text());
    push(m_folderHistory, m_folder->text());
    setModel(m_names, m_nameHistory);
    setModel(m_text, m_textHistory);
    setModel(m_folder, m_folderHistory);
    saveState();
}

/// The fields and options as entered (no histories): the part of find.json that layouts keep too
/// (Layouts::capture). setFields takes them back.
QJsonObject FindPanel::fields() const
{
    return QJsonObject{
        {"names", m_names->text()},
        {"nameMode", nameModeKey(m_nameMode->currentData().toInt())},
        {"text", m_text->text()},
        {"textMode", textModeKey(m_textMode->currentData().toInt())},
        {"caseSensitive", m_case->isChecked()},
        {"subfolders", m_sub->isChecked()},
        {"keepFolder", m_keep->isChecked()},
        {"toPreview", m_toPreview->isChecked()},
        {"folder", m_folder->text()},
    };
}

/// Fills the fields and options from what fields() gave (find.json, a layout); missing entries get the
/// defaults, an empty folder keeps the folder shown.
void FindPanel::setFields(const QJsonObject& o)
{
    m_names->setText(o.value("names").toString());
    m_nameMode->setCurrentIndex(qMax(0, m_nameMode->findData(o.value("nameMode").toString() == QLatin1String("regex") ? NameRegex : NameWildcards)));
    m_text->setText(o.value("text").toString());
    const QString tm = o.value("textMode").toString();
    m_textMode->setCurrentIndex(qMax(0, m_textMode->findData(tm == QLatin1String("regex") ? TextRegex
                                                             : tm == QLatin1String("wildcards") ? TextWildcards : TextPlain)));
    m_case->setChecked(o.value("caseSensitive").toBool());
    m_sub->setChecked(o.value("subfolders").toBool(true));
    m_keep->setChecked(o.value("keepFolder").toBool());
    m_toPreview->setChecked(o.value("toPreview").toBool(true));
    if (const QString folder = o.value("folder").toString(); !folder.isEmpty()) setFolder(folder);
}

/// Writes the fields, the options and the histories to find.json.
void FindPanel::saveState()
{
    if (m_saveTimer) m_saveTimer->stop();
    QJsonObject o = fields();
    o["history"] = QJsonObject{{"names", QJsonArray::fromStringList(m_nameHistory)},
                               {"texts", QJsonArray::fromStringList(m_textHistory)},
                               {"folders", QJsonArray::fromStringList(m_folderHistory)}};
    UtilsJson::write(stateFile(), o);
}

/// Reads find.json (see saveState) into the panel.
void FindPanel::loadState()
{
    const QJsonObject o = UtilsJson::read(stateFile());
    if (o.isEmpty()) return;
    m_loadingState = true;
    setFields(o);
    auto list = [](const QJsonValue& v) {
        QStringList out;
        for (const QJsonValue& e : v.toArray())
            if (const QString s = e.toString(); !s.isEmpty() && out.size() < kHistory) out << s;
        return out;
    };
    const QJsonObject h = o.value("history").toObject();
    m_nameHistory = list(h.value("names"));
    m_textHistory = list(h.value("texts"));
    m_folderHistory = list(h.value("folders"));
    setModel(m_names, m_nameHistory);
    setModel(m_text, m_textHistory);
    setModel(m_folder, m_folderHistory);
    m_loadingState = false;
}

bool FindPanel::eventFilter(QObject* obj, QEvent* e)
{
    auto* edit = qobject_cast<QLineEdit*>(obj);
    if (edit && e->type() == QEvent::KeyPress && edit->completer()) {
        auto* ke = static_cast<QKeyEvent*>(e);
        if (ke->key() == Qt::Key_Down && edit->text().isEmpty() && !edit->completer()->popup()->isVisible()) {
            edit->completer()->setCompletionPrefix(QString());   // every entry
            edit->completer()->complete();
            return true;
        }
    }
    return QWidget::eventFilter(obj, e);
}
