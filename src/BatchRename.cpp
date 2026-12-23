// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "BatchRename.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSpinBox>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace BatchRename {

static QString stem(const QString& name)
{
    const int dot = name.lastIndexOf('.');
    return dot > 0 ? name.left(dot) : name;   // ".bashrc" has no extension
}
static QString ext(const QString& name)
{
    const int dot = name.lastIndexOf('.');
    return dot > 0 ? name.mid(dot + 1) : QString();
}

static QString titleCase(const QString& s)
{
    QString out = s.toLower();
    bool start = true;
    for (QChar& c : out) {
        if (start && c.isLetter()) c = c.toUpper();
        start = !c.isLetterOrNumber() && c != '\'';
    }
    return out;
}

QString expand(const QString& fileName, const QFileInfo& fi, int index, const Options& o)
{
    const QString e = ext(fileName);
    QString pattern = o.pattern.isEmpty() ? QStringLiteral("[F]") : o.pattern;
    if (e.isEmpty()) pattern.replace(QLatin1String(".[E]"), QString(), Qt::CaseInsensitive);
    const qint64 counter = qint64(o.counterStart) + qint64(index) * o.counterStep;
    QString out;
    for (int i = 0; i < pattern.size(); ++i) {
        if (pattern.at(i) == '[' && i + 2 < pattern.size() && pattern.at(i + 2) == ']') {
            const QChar t = pattern.at(i + 1).toUpper();
            QString v;
            bool known = true;
            switch (t.unicode()) {
            case 'N': v = stem(fileName); break;
            case 'E': v = e; break;
            case 'F': v = fileName; break;
            case 'C': v = QStringLiteral("%1").arg(counter, qMax(1, o.counterDigits), 10, QChar('0')); break;
            case 'D': v = fi.lastModified().toString(QStringLiteral("yyyyMMdd")); break;
            case 'T': v = fi.lastModified().toString(QStringLiteral("hhmmss")); break;
            case 'P': v = QFileInfo(fi.absolutePath()).fileName(); break;
            default: known = false;
            }
            if (known) { out += v; i += 2; continue; }
        }
        out += pattern.at(i);
    }

    // find/replace and case work on the name part only, if wanted
    QString base = out, tail;
    if (o.keepExtension) {
        const QString e2 = ext(out);
        if (!e2.isEmpty()) { base = stem(out); tail = '.' + e2; }
    }
    if (!o.find.isEmpty()) {
        if (o.regex) {
            QRegularExpression re(o.find, o.caseSensitive ? QRegularExpression::NoPatternOption
                                                          : QRegularExpression::CaseInsensitiveOption);
            if (re.isValid()) {
                QString rep;   // $1 -> \1 (Qt's form of a group reference)
                for (int i = 0; i < o.replace.size(); ++i) {
                    if (o.replace.at(i) == '$' && i + 1 < o.replace.size() && o.replace.at(i + 1).isDigit()) rep += '\\';
                    else rep += o.replace.at(i);
                }
                base.replace(re, rep);
            }
        } else {
            base.replace(o.find, o.replace, o.caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive);
        }
    }
    switch (o.caseMode) {
    case Case::Lower: base = base.toLower(); break;
    case Case::Upper: base = base.toUpper(); break;
    case Case::Title: base = titleCase(base); break;
    case Case::Keep: break;
    }
    return base + tail;
}

static QString invalidReason(const QString& name)
{
    if (name.trimmed().isEmpty()) return QObject::tr("empty name");
    if (name == "." || name == "..") return QObject::tr("not a valid name");
    if (name.contains('/')) return QObject::tr("contains \"/\"");
#ifdef Q_OS_WIN
    static const QString bad = QStringLiteral("\\:*?\"<>|");
    for (QChar c : name) if (bad.contains(c) || c.unicode() < 32) return QObject::tr("contains \"%1\"").arg(c);
    if (name.endsWith('.') || name.endsWith(' ')) return QObject::tr("ends with a dot or space");
#endif
    return {};
}

static QString key(const QString& path)
{
#ifdef Q_OS_WIN
    return QDir::cleanPath(path).toLower();   // case-insensitive file system
#else
    return QDir::cleanPath(path);
#endif
}

QList<Item> plan(const QStringList& paths, const Options& o)
{
    QList<Item> items;
    QSet<QString> sources;
    for (const QString& p : paths) sources.insert(key(p));
    QHash<QString, int> targets;   // target key -> how many
    for (int i = 0; i < paths.size(); ++i) {
        const QFileInfo fi(paths[i]);
        Item it;
        it.path = fi.absoluteFilePath();
        it.newName = expand(fi.fileName(), fi, i, o);
        if (it.newName == fi.fileName()) it.status = Item::Unchanged;
        else if (const QString why = invalidReason(it.newName); !why.isEmpty()) { it.status = Item::Invalid; it.message = why; }
        else it.status = Item::Ok;
        targets[key(fi.absolutePath() + '/' + it.newName)]++;
        items << it;
    }
    for (Item& it : items) {
        if (it.status != Item::Ok) continue;
        const QString target = QFileInfo(it.path).absolutePath() + '/' + it.newName;
        if (targets.value(key(target)) > 1) { it.status = Item::Duplicate; it.message = QObject::tr("same new name twice"); continue; }
        // a file that is renamed away in this batch frees its name; a case-only change is fine
        const bool caseOnly = key(target) == key(it.path);
        if (!caseOnly && !sources.contains(key(target)) && (QFileInfo::exists(target) || QFileInfo(target).isSymLink())) {
            it.status = Item::Exists;
            it.message = QObject::tr("already exists");
        }
    }
    return items;
}

bool hasErrors(const QList<Item>& items)
{
    for (const Item& it : items)
        if (it.status == Item::Invalid || it.status == Item::Duplicate || it.status == Item::Exists) return true;
    return false;
}

bool apply(const QList<Item>& items, QString* error)
{
    if (hasErrors(items)) { if (error) *error = QObject::tr("Some new names are not possible"); return false; }
    // Two steps through temporary names, so swaps (a <-> b) and case-only changes work.
    struct Step { QString from, tmp, to; };
    QList<Step> steps;
    int n = 0;
    for (const Item& it : items) {
        if (it.status != Item::Ok) continue;
        const QFileInfo fi(it.path);
        QString tmp;
        do { tmp = fi.absolutePath() + QStringLiteral("/.dirmaestro-rename-%1-%2").arg(n++).arg(fi.fileName()); }
        while (QFileInfo::exists(tmp));
        steps << Step{it.path, tmp, fi.absolutePath() + '/' + it.newName};
    }
    QDir d;
    int first = 0, second = 0;
    auto rollback = [&] {
        for (int i = second - 1; i >= 0; --i) d.rename(steps[i].to, steps[i].tmp);
        for (int i = first - 1; i >= 0; --i) d.rename(steps[i].tmp, steps[i].from);
    };
    for (; first < steps.size(); ++first) {
        if (!d.rename(steps[first].from, steps[first].tmp)) {
            if (error) *error = QObject::tr("Could not rename \"%1\"").arg(QFileInfo(steps[first].from).fileName());
            rollback();
            return false;
        }
    }
    for (; second < steps.size(); ++second) {
        if (QFileInfo::exists(steps[second].to) || !d.rename(steps[second].tmp, steps[second].to)) {
            if (error) *error = QObject::tr("Could not rename \"%1\" to \"%2\"")
                                    .arg(QFileInfo(steps[second].from).fileName(), QFileInfo(steps[second].to).fileName());
            rollback();
            return false;
        }
    }
    return true;
}

} // namespace BatchRename

// ------------------------------------------------------------------ dialog

using namespace BatchRename;

BatchRenameDialog::BatchRenameDialog(const QStringList& paths, QWidget* parent)
    : QDialog(parent), m_paths(paths)
{
    setWindowTitle(tr("Batch Rename"));
    resize(820, 560);
    auto* root = new QVBoxLayout(this);
    auto* top = new QHBoxLayout;
    root->addLayout(top);

    auto* nameBox = new QGroupBox(tr("New name"));
    auto* nf = new QFormLayout(nameBox);
    auto* patternRow = new QHBoxLayout;
    m_pattern = new QLineEdit(QStringLiteral("[F]"));
    m_pattern->setObjectName("renamePattern");
    m_pattern->setToolTip(tr("[N] name  [E] extension  [F] full name  [C] counter  [D] date  [T] time  [P] parent folder"));
    auto* tokens = new QToolButton;
    tokens->setText(tr("Insert"));
    tokens->setPopupMode(QToolButton::InstantPopup);
    auto* tm = new QMenu(tokens);
    const QList<QPair<QString, QString>> tokenList{{"[N]", tr("Name without extension")}, {"[E]", tr("Extension")},
        {"[F]", tr("Full name")}, {"[C]", tr("Counter")}, {"[D]", tr("Modified date (yyyyMMdd)")},
        {"[T]", tr("Modified time (hhmmss)")}, {"[P]", tr("Parent folder name")}};
    for (const auto& t : tokenList) {
        QAction* a = tm->addAction(t.first + "  " + t.second);
        const QString tok = t.first;
        connect(a, &QAction::triggered, this, [this, tok] { m_pattern->insert(tok); m_pattern->setFocus(); });
    }
    tokens->setMenu(tm);
    patternRow->addWidget(m_pattern, 1);
    patternRow->addWidget(tokens);
    nf->addRow(tr("Pattern"), patternRow);
    auto* counter = new QHBoxLayout;
    m_start = new QSpinBox; m_start->setRange(0, 999999); m_start->setValue(1); m_start->setObjectName("renameStart");
    m_step = new QSpinBox; m_step->setRange(1, 1000); m_step->setValue(1);
    m_digits = new QSpinBox; m_digits->setRange(1, 10); m_digits->setValue(1); m_digits->setObjectName("renameDigits");
    counter->addWidget(new QLabel(tr("start")));
    counter->addWidget(m_start);
    counter->addWidget(new QLabel(tr("step")));
    counter->addWidget(m_step);
    counter->addWidget(new QLabel(tr("digits")));
    counter->addWidget(m_digits);
    nf->addRow(tr("Counter [C]"), counter);
    m_caseMode = new QComboBox;
    m_caseMode->setObjectName("renameCase");
    m_caseMode->addItems({tr("Keep"), tr("lower case"), tr("UPPER CASE"), tr("Title Case")});
    nf->addRow(tr("Case"), m_caseMode);
    top->addWidget(nameBox, 1);

    auto* findBox = new QGroupBox(tr("Find and replace"));
    auto* ff = new QFormLayout(findBox);
    m_find = new QLineEdit; m_find->setObjectName("renameFind");
    m_replace = new QLineEdit; m_replace->setObjectName("renameReplace");
    m_regex = new QCheckBox(tr("Regular expression (groups as $1)"));
    m_regex->setObjectName("renameRegex");
    m_case = new QCheckBox(tr("Match case"));
    m_keepExt = new QCheckBox(tr("Leave the extension alone"));
    m_keepExt->setChecked(true);
    ff->addRow(tr("Find"), m_find);
    ff->addRow(tr("Replace with"), m_replace);
    ff->addRow(QString(), m_regex);
    ff->addRow(QString(), m_case);
    ff->addRow(QString(), m_keepExt);
    top->addWidget(findBox, 1);

    m_preview = new QTreeWidget;
    m_preview->setObjectName("renamePreview");
    m_preview->setHeaderLabels({tr("Old name"), tr("New name"), QString()});   // the last column: no title
    m_preview->setRootIsDecorated(false);
    m_preview->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_preview->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    root->addWidget(m_preview, 1);
    m_status = new QLabel;
    root->addWidget(m_status);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    m_ok = buttons->addButton(tr("Rename"), QDialogButtonBox::AcceptRole);
    m_ok->setObjectName("renameOk");
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_ok, &QPushButton::clicked, this, [this] { if (renameNow()) accept(); });

    for (QLineEdit* e : {m_pattern, m_find, m_replace}) connect(e, &QLineEdit::textChanged, this, &BatchRenameDialog::update);
    for (QSpinBox* s : {m_start, m_step, m_digits}) connect(s, &QSpinBox::valueChanged, this, &BatchRenameDialog::update);
    for (QCheckBox* c : {m_regex, m_case, m_keepExt}) connect(c, &QCheckBox::toggled, this, &BatchRenameDialog::update);
    connect(m_caseMode, &QComboBox::currentIndexChanged, this, &BatchRenameDialog::update);
    update();
}

Options BatchRenameDialog::options() const
{
    Options o;
    o.pattern = m_pattern->text();
    o.counterStart = m_start->value();
    o.counterStep = m_step->value();
    o.counterDigits = m_digits->value();
    o.find = m_find->text();
    o.replace = m_replace->text();
    o.regex = m_regex->isChecked();
    o.caseSensitive = m_case->isChecked();
    o.keepExtension = m_keepExt->isChecked();
    o.caseMode = Case(m_caseMode->currentIndex());
    return o;
}

void BatchRenameDialog::update()
{
    const Options o = options();
    bool badRegex = false;
    if (o.regex && !o.find.isEmpty()) badRegex = !QRegularExpression(o.find).isValid();
    m_find->setStyleSheet(badRegex ? "QLineEdit{border:1px solid red;}" : QString());
    m_items = plan(m_paths, o);
    m_preview->clear();
    int changes = 0, errors = 0;
    for (const Item& it : std::as_const(m_items)) {
        auto* row = new QTreeWidgetItem(m_preview, {QFileInfo(it.path).fileName(), it.newName, it.message});
        if (it.status == Item::Ok) ++changes;
        if (it.status == Item::Invalid || it.status == Item::Duplicate || it.status == Item::Exists) {
            ++errors;
            for (int c = 0; c < 3; ++c) row->setForeground(c, QColor(0xd0, 0x30, 0x30));
        } else if (it.status == Item::Unchanged) {
            row->setForeground(1, palette().color(QPalette::Disabled, QPalette::Text));
        }
    }
    m_status->setText(errors ? tr("%n name(s) cannot be used", nullptr, errors)
                             : tr("%n of %1 will be renamed", nullptr, changes).arg(m_items.size()));
    m_ok->setEnabled(changes > 0 && errors == 0);
}

bool BatchRenameDialog::renameNow()
{
    update();   // the folder may have changed meanwhile
    QString err;
    if (!apply(m_items, &err)) { m_status->setText(err); return false; }
    return true;
}
