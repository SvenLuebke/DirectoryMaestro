// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "IcoReader.h"
#include "ToolDialogs.h"
#include <QFileDialog>
#include "SettingsSets.h"
#include <QListWidget>
#include <QEvent>
#include <QSignalBlocker>
#include "Layouts.h"
#include <QDir>
#include "FolderTab.h"
#include "Undo.h"
#include "Async.h"
#include "CommandRegistry.h"
#include "FilePane.h"
#include "Icons.h"
#include <QElapsedTimer>
#include "FolderSize.h"
#include "Window.h"

#include <QApplication>
#include <QCheckBox>
#include <QDateTimeEdit>
#include <QDialogButtonBox>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMimeDatabase>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWheelEvent>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
#include <sys/stat.h>

// ------------------------------------------------------------------ Show

ImageViewer::ImageViewer(const QStringList& files, int start, QWidget* parent)
    : QWidget(parent, Qt::Window), m_files(files)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setObjectName("imageViewer");
    resize(1000, 700);
    QPalette pal = palette();
    pal.setColor(QPalette::Window, Qt::black);
    setPalette(pal);
    setAutoFillBackground(true);
    showIndex(start);
}

bool ImageViewer::isImage(const QString& path)
{
    static const QList<QByteArray> fmts = QImageReader::supportedImageFormats();
    const QByteArray ext = QFileInfo(path).suffix().toLower().toLatin1();
    return fmts.contains(ext) || ext == "ico" || ext == "cur";
}

void ImageViewer::showIndex(int i)
{
    if (m_files.isEmpty()) return;
    m_index = (i % int(m_files.size()) + int(m_files.size())) % int(m_files.size());
    m_image = IcoReader::readImage(m_files.at(m_index));
    setWindowTitle(QStringLiteral("%1 (%2/%3)%4").arg(QFileInfo(m_files.at(m_index)).fileName()).arg(m_index + 1).arg(m_files.size())
                       .arg(m_image.isNull() ? QStringLiteral(" - ") + tr("cannot be shown") : QStringLiteral(" - %1 x %2").arg(m_image.width()).arg(m_image.height())));
    update();
}

void ImageViewer::keyPressEvent(QKeyEvent* e)
{
    switch (e->key()) {
    case Qt::Key_Right: case Qt::Key_Space: case Qt::Key_PageDown: showIndex(m_index + 1); return;
    case Qt::Key_Left: case Qt::Key_Backspace: case Qt::Key_PageUp: showIndex(m_index - 1); return;
    case Qt::Key_Home: showIndex(0); return;
    case Qt::Key_End: showIndex(int(m_files.size()) - 1); return;
    case Qt::Key_F: isFullScreen() ? showNormal() : showFullScreen(); return;
    case Qt::Key_Escape: close(); return;
    default: QWidget::keyPressEvent(e);
    }
}

void ImageViewer::mouseDoubleClickEvent(QMouseEvent*) { isFullScreen() ? showNormal() : showFullScreen(); }

void ImageViewer::wheelEvent(QWheelEvent* e) { showIndex(m_index + (e->angleDelta().y() < 0 ? 1 : -1)); }

void ImageViewer::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    if (m_image.isNull()) {
        p.setPen(Qt::white);
        p.drawText(rect(), Qt::AlignCenter, tr("This picture cannot be shown"));
        return;
    }
    QSize s = m_image.size();
    if (s.width() > width() || s.height() > height()) s.scale(size(), Qt::KeepAspectRatio);   // never enlarged
    const QRect r(QPoint((width() - s.width()) / 2, (height() - s.height()) / 2), s);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(r, m_image);
}

// ------------------------------------------------------------------ Properties

PropertiesDialog::PropertiesDialog(const QStringList& paths, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(paths.size() == 1 ? tr("Properties of %1").arg(QFileInfo(paths.first()).fileName())
                                     : tr("Properties of %n items", nullptr, int(paths.size())));
    auto* lay = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    lay->addLayout(form);
    const QLocale loc;
    auto row = [&](const QString& label, const QString& value, const char* name) {
        auto* l = new QLabel(value, this);
        l->setObjectName(QLatin1String(name));
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        l->setWordWrap(true);
        form->addRow(label, l);
        return l;
    };
    qint64 bytes = 0;
    QStringList dirs;
    for (const QString& p : paths) {
        const QFileInfo fi(p);
        if (fi.isDir() && !fi.isSymLink()) dirs << p; else bytes += fi.size();
    }
    if (paths.size() == 1) {
        const QFileInfo fi(paths.first());
        row(tr("Name:"), fi.fileName(), "propName");
        row(tr("Location:"), QDir::toNativeSeparators(fi.absolutePath()), "propLocation");
        row(tr("Type:"), fi.isDir() ? tr("Folder") : QMimeDatabase().mimeTypeForFile(fi).comment(), "propType");
        if (fi.isSymLink()) row(tr("Link to:"), QDir::toNativeSeparators(fi.symLinkTarget()), "propTarget");
        row(tr("Created:"), loc.toString(fi.birthTime(), QLocale::LongFormat), "propCreated");
        row(tr("Modified:"), loc.toString(fi.lastModified(), QLocale::LongFormat), "propModified");
        row(tr("Accessed:"), loc.toString(fi.lastRead(), QLocale::LongFormat), "propAccessed");
        row(tr("Owner:"), fi.owner() + QStringLiteral(" / ") + fi.group(), "propOwner");
        row(tr("Attributes:"), Attr::describe(fi.absoluteFilePath()), "propAttr");
    } else {
        row(tr("Items:"), tr("%n item(s)", nullptr, int(paths.size())), "propCount");
        row(tr("Location:"), QDir::toNativeSeparators(QFileInfo(paths.first()).absolutePath()), "propLocation");
    }
    QLabel* size = row(tr("Size:"), QString(), "propSize");
    auto show = [size, loc](qint64 b, qint64 files, qint64 folders, bool done) {
        QString t = QStringLiteral("%1 (%2 bytes)").arg(FolderSize::sizeText(b), loc.toString(b));
        if (folders > 0 || files > 1) t += QStringLiteral(", ") + tr("%1 file(s), %2 folder(s)").arg(loc.toString(files), loc.toString(folders));
        if (!done) t += QStringLiteral(" ...");
        size->setText(t);
    };
    const qint64 fileCount = paths.size() - dirs.size();
    show(bytes, fileCount, dirs.size(), dirs.isEmpty());
    if (!dirs.isEmpty()) {
        QPointer<QLabel> guard(size);
        Async::run(this, [dirs] {
            FolderSize::Result total;
            for (const QString& d : dirs) {
                const FolderSize::Result r = FolderSize::compute(d);
                total.bytes += r.bytes; total.files += r.files; total.dirs += r.dirs;
            }
            return total;
        }, [show, bytes, fileCount, dirs](FolderSize::Result r) {
            show(bytes + r.bytes, fileCount + r.files, dirs.size() + r.dirs, true);
        });
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(buttons);
}

// ------------------------------------------------------------------ SetAttr

namespace Attr {

QString describe(const QString& path)
{
#ifdef Q_OS_WIN
    const DWORD a = GetFileAttributesW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()));
    if (a == INVALID_FILE_ATTRIBUTES) return {};
    QString s;
    if (a & FILE_ATTRIBUTE_READONLY) s += 'r';
    if (a & FILE_ATTRIBUTE_HIDDEN) s += 'h';
    if (a & FILE_ATTRIBUTE_SYSTEM) s += 's';
    if (a & FILE_ATTRIBUTE_ARCHIVE) s += 'a';
    return s.isEmpty() ? QStringLiteral("-") : s;
#else
    struct stat st{};
    if (::stat(QFile::encodeName(path).constData(), &st) != 0) return {};
    QString s;
    const char* rwx = "rwxrwxrwx";
    for (int i = 0; i < 9; ++i) s += (st.st_mode & (0400u >> i)) ? QLatin1Char(rwx[i]) : QLatin1Char('-');
    return s + QStringLiteral(" (%1)").arg(st.st_mode & 07777, 4, 8, QLatin1Char('0'));
#endif
}

bool apply(const QString& path, const QString& change, QString* err)
{
    const QString c = change.trimmed();
    if (c.isEmpty()) return true;
#ifdef Q_OS_WIN
    const std::wstring p = QDir::toNativeSeparators(path).toStdWString();
    DWORD a = GetFileAttributesW(p.c_str());
    if (a == INVALID_FILE_ATTRIBUTES) { if (err) *err = QObject::tr("not found"); return false; }
    bool add = true;
    for (QChar ch : c) {
        if (ch == u'+') { add = true; continue; }
        if (ch == u'-') { add = false; continue; }
        DWORD bit = 0;
        switch (ch.toLower().unicode()) {
        case 'r': bit = FILE_ATTRIBUTE_READONLY; break;
        case 'h': bit = FILE_ATTRIBUTE_HIDDEN; break;
        case 's': bit = FILE_ATTRIBUTE_SYSTEM; break;
        case 'a': bit = FILE_ATTRIBUTE_ARCHIVE; break;
        default: if (err) *err = QObject::tr("unknown attribute \"%1\"").arg(ch); return false;
        }
        a = add ? (a | bit) : (a & ~bit);
    }
    a &= ~DWORD(FILE_ATTRIBUTE_DIRECTORY);
    if (!SetFileAttributesW(p.c_str(), a ? a : FILE_ATTRIBUTE_NORMAL)) {
        if (err) *err = QObject::tr("Windows error %1").arg(GetLastError());
        return false;
    }
    return true;
#else
    struct stat st{};
    const QByteArray p = QFile::encodeName(path);
    if (::stat(p.constData(), &st) != 0) { if (err) *err = QObject::tr("not found"); return false; }
    mode_t mode = st.st_mode & 07777;
    static const QRegularExpression octal(QStringLiteral("^[0-7]{3,4}$"));
    if (octal.match(c).hasMatch()) {
        mode = mode_t(c.toUInt(nullptr, 8));
    } else {
        bool add = true;
        for (int i = 0; i < c.size(); ++i) {
            const QChar ch = c.at(i);
            if (ch == u'+') { add = true; continue; }
            if (ch == u'-') { add = false; continue; }
            mode_t bits = 0;
            if (ch.isDigit()) {   // "+0100": octal bits
                int j = i;
                while (j < c.size() && c.at(j).isDigit()) ++j;
                bits = mode_t(c.mid(i, j - i).toUInt(nullptr, 8));
                i = j - 1;
            } else {
                switch (ch.toLower().unicode()) {
                case 'r':   // read-only: +r takes the write bits away, -r gives the owner write access
                    if (add) mode &= mode_t(~0222); else mode |= 0200;
                    continue;
                case 'x': bits = 0111; break;
                case 'w': bits = 0200; break;
                default: if (err) *err = QObject::tr("unknown attribute \"%1\"").arg(ch); return false;
                }
            }
            mode = add ? (mode | bits) : (mode & ~bits);
        }
    }
    if (::chmod(p.constData(), mode) != 0) { if (err) *err = QString::fromLocal8Bit(strerror(errno)); return false; }
    return true;
#endif
}

} // namespace Attr

SetAttrDialog::SetAttrDialog(const QStringList& paths, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Set Attributes"));
    auto* lay = new QVBoxLayout(this);
    lay->addWidget(new QLabel(paths.size() == 1 ? QFileInfo(paths.first()).fileName()
                                                : tr("%n item(s)", nullptr, int(paths.size())), this));
    auto* grid = new QGridLayout;
    lay->addLayout(grid);
    // which bits are set on all / some of the items
    auto stateOf = [&paths](const std::function<bool(const QString&)>& has) {
        int n = 0;
        for (const QString& p : paths) n += has(p);
        return n == 0 ? Qt::Unchecked : n == paths.size() ? Qt::Checked : Qt::PartiallyChecked;
    };
    auto addBox = [&](const QString& text, uint bit, Qt::CheckState s, int r, int c, const QString& name) {
        auto* b = new QCheckBox(text, this);
        b->setObjectName(name);
        b->setTristate(s == Qt::PartiallyChecked);
        b->setCheckState(s);
        b->setProperty("start", int(s));
        grid->addWidget(b, r, c);
        m_boxes << b;
        m_bits << bit;
    };
#ifdef Q_OS_WIN
    const QList<std::tuple<QString, char, QString>> attrs{{tr("Read-only"), 'r', "attrR"}, {tr("Hidden"), 'h', "attrH"},
                                                          {tr("System"), 's', "attrS"}, {tr("Archive"), 'a', "attrA"}};
    int r = 0;
    for (const auto& [text, letter, name] : attrs) {
        const char l = letter;
        addBox(text, uint(l), stateOf([l](const QString& p) { return Attr::describe(p).contains(QLatin1Char(l)); }), r++, 0, name);
    }
#else
    const QStringList who{tr("Owner"), tr("Group"), tr("Others")}, what{tr("Read"), tr("Write"), tr("Execute")};
    for (int w = 0; w < 3; ++w) {
        grid->addWidget(new QLabel(who.at(w), this), w + 1, 0);
        for (int k = 0; k < 3; ++k) {
            const uint bit = 0400u >> (w * 3 + k);
            if (w == 0) grid->addWidget(new QLabel(what.at(k), this), 0, k + 1);
            addBox(QString(), bit, stateOf([bit](const QString& p) {
                struct stat st{};
                return ::stat(QFile::encodeName(p).constData(), &st) == 0 && (st.st_mode & bit);
            }), w + 1, k + 1, QStringLiteral("perm%1").arg(bit, 0, 8));
        }
    }
#endif
    auto* timeRow = new QHBoxLayout;
    m_timeOn = new QCheckBox(tr("Set modified time:"), this);
    m_timeOn->setObjectName("attrTimeOn");
    m_time = new QDateTimeEdit(QFileInfo(paths.value(0)).lastModified(), this);
    m_time->setObjectName("attrTime");
    m_time->setCalendarPopup(true);
    m_time->setDisplayFormat(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    m_time->setEnabled(false);
    connect(m_timeOn, &QCheckBox::toggled, m_time, &QWidget::setEnabled);
    timeRow->addWidget(m_timeOn);
    timeRow->addWidget(m_time, 1);
    lay->addLayout(timeRow);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(buttons);
}

QString SetAttrDialog::attrChange() const
{
    QString out;
    for (int i = 0; i < m_boxes.size(); ++i) {
        const Qt::CheckState s = m_boxes.at(i)->checkState();
        if (int(s) == m_boxes.at(i)->property("start").toInt() || s == Qt::PartiallyChecked) continue;   // untouched
        out += s == Qt::Checked ? '+' : '-';
#ifdef Q_OS_WIN
        out += QChar(char(m_bits.at(i)));
#else
        out += QStringLiteral("%1").arg(m_bits.at(i), 4, 8, QLatin1Char('0'));
#endif
    }
    return out;
}

bool SetAttrDialog::changeTime() const { return m_timeOn->isChecked(); }
QDateTime SetAttrDialog::time() const { return m_time->dateTime(); }

// ------------------------------------------------------------------ Help

HelpDialog::HelpDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Directory Maestro Help"));
    resize(760, 600);
    auto* lay = new QVBoxLayout(this);
    auto* intro = new QLabel(tr("Every command can be put on a toolbar button, a menu or a hotkey (Settings > Customize "
                                "Toolbars). Arguments are given as JSON ({\"move\": true}) or as one line: "
                                "<tt>Copy MOVE TO=D:\\Backup</tt>. The README in the Directory Maestro folder describes everything "
                                "in detail."), this);
    intro->setWordWrap(true);
    lay->addWidget(intro);
    auto* filter = new QLineEdit(this);
    filter->setPlaceholderText(tr("Search commands"));
    filter->setObjectName("helpFilter");
    lay->addWidget(filter);
    auto* table = new QTableWidget(this);
    table->setObjectName("helpCommands");
    table->setColumnCount(3);
    table->setHorizontalHeaderLabels({tr("Command"), tr("Id"), tr("Group")});
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setAlternatingRowColors(true);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    const auto cmds = CommandRegistry::instance().all();
    table->setRowCount(int(cmds.size()));
    for (int i = 0; i < cmds.size(); ++i) {
        table->setItem(i, 0, new QTableWidgetItem(Icons::get(cmds.at(i)->iconName), cmds.at(i)->text));
        table->setItem(i, 1, new QTableWidgetItem(cmds.at(i)->id));
        table->setItem(i, 2, new QTableWidgetItem(CommandRegistry::category(cmds.at(i)->id)));
    }
    table->setSortingEnabled(true);
    table->sortByColumn(0, Qt::AscendingOrder);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setStretchLastSection(true);
    lay->addWidget(table, 1);
    connect(filter, &QLineEdit::textChanged, table, [table](const QString& t) {
        for (int r = 0; r < table->rowCount(); ++r)
            table->setRowHidden(r, !t.isEmpty() && !table->item(r, 0)->text().contains(t, Qt::CaseInsensitive)
                                       && !table->item(r, 1)->text().contains(t, Qt::CaseInsensitive));
    });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(buttons);
}

// ------------------------------------------------------------------ undo history

UndoHistoryDialog::UndoHistoryDialog(Window* window, QWidget* parent) : QDialog(parent), m_window(window)
{
    setWindowTitle(tr("Undo History"));
    setObjectName("undoHistory");
    resize(620, 380);
    auto* lay = new QVBoxLayout(this);
    m_info = new QLabel;
    m_info->setWordWrap(true);
    lay->addWidget(m_info);
    m_list = new QTreeWidget;
    m_list->setObjectName("undoList");
    m_list->setHeaderLabels({tr("Time"), tr("Action")});
    m_list->setRootIsDecorated(false);
    m_list->setAlternatingRowColors(true);
    m_list->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    lay->addWidget(m_list, 1);
    auto* buttons = new QDialogButtonBox;
    QPushButton* undo = buttons->addButton(tr("Undo to Here"), QDialogButtonBox::ActionRole);
    undo->setObjectName("undoToHere");
    QPushButton* clear = buttons->addButton(tr("Clear History"), QDialogButtonBox::ResetRole);
    clear->setObjectName("undoClear");
    buttons->addButton(QDialogButtonBox::Close);
    lay->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(undo, &QPushButton::clicked, this, [this] {
        const int row = m_list->indexOfTopLevelItem(m_list->currentItem());
        if (row >= 0) undoTo(row);
    });
    connect(clear, &QPushButton::clicked, this, [this] { Undo::clear(); refill(); });
    connect(m_list, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it) { undoTo(m_list->indexOfTopLevelItem(it)); });
    connect(m_list, &QTreeWidget::currentItemChanged, this, [undo](QTreeWidgetItem* it) { undo->setEnabled(it != nullptr); });
    refill();
}

void UndoHistoryDialog::refill()
{
    m_list->clear();
    const QList<Undo::Step> steps = Undo::history();
    for (int i = int(steps.size()) - 1; i >= 0; --i) {
        const Undo::Step& s = steps.at(i);
        auto* it = new QTreeWidgetItem({QLocale().toString(s.when, QLocale::ShortFormat), Undo::describe(s)});
        QStringList tip;
        for (const auto& p : s.items) tip << QDir::toNativeSeparators(p.first.isEmpty() ? p.second : p.first);
        it->setToolTip(1, tip.mid(0, 20).join('\n') + (tip.size() > 20 ? QStringLiteral("\n...") : QString()));
        m_list->addTopLevelItem(it);
    }
    if (m_list->topLevelItemCount() > 0) m_list->setCurrentItem(m_list->topLevelItem(0));
    m_info->setText(Undo::maxSteps() <= 0
        ? tr("Undo is switched off (Preferences > Windows > Undo).")
        : tr("The last %1 file actions are kept. Undo to Here takes back the selected action and every newer one. "
             "Permanent deletes and actions on servers or in archives cannot be undone.").arg(Undo::maxSteps()));
}

bool UndoHistoryDialog::undoTo(int row)
{
    if (row < 0) return false;
    QString msg;
    const bool ok = Undo::undoSteps(row + 1, &msg);
    if (m_window) {
        m_window->showMessage(msg, 8000);
        for (FolderTab* t : m_window->allTabs()) t->pane()->refresh();
    }
    refill();
    return ok;
}

// ------------------------------------------------------------------ reset configuration

/// The Reset Configuration dialog: on the left what to reset (all configuration, only the layout in use,
/// everything, own choice), as narrow as its texts; on the right a line on that choice, the parts as check boxes
/// in two columns (the configuration; what is not part of it) and the line on the box under the mouse; below
/// them a backup, and Reset and Restart / Reset and Quit.
/// Starts with "All configuration": scripts, SFTP bookmarks and passwords stay.
ResetConfigDialog::ResetConfigDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Reset Configuration"));
    setObjectName("resetConfig");
    auto* lay = new QVBoxLayout(this);
    auto* cols = new QHBoxLayout;
    m_choices = new QListWidget;
    m_choices->setObjectName("resetChoices");
    const QList<QPair<QString, int>> choices{
        {tr("All configuration"), SettingsSets::kResetConfiguration},
        {tr("Only the layout \"%1\"").arg(Layouts::current()), SettingsSets::ResetLayout},
        {tr("Everything (like a fresh install)"), SettingsSets::kResetEverything},
        {tr("Own choice"), -1},
    };
    for (const auto& [text, parts] : choices) {
        auto* it = new QListWidgetItem(text, m_choices);
        it->setData(Qt::UserRole, parts);
    }
    m_choices->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_choices->setFixedWidth(qMin(m_choices->sizeHintForColumn(0), 320) + 2 * m_choices->frameWidth() + 12);
    m_choices->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    cols->addWidget(m_choices);
    auto* right = new QVBoxLayout;
    m_about = new QLabel;
    m_about->setObjectName("resetAbout");
    m_about->setWordWrap(true);
    right->addWidget(m_about);

    auto* grid = new QGridLayout;
    auto* outside = new QLabel(QStringLiteral("<small>%1</small>").arg(tr("Not part of the configuration:")));
    grid->addWidget(outside, 0, 1);
    int rows[2] = {0, 1};   // column 0: the configuration, column 1: below its heading
    for (const SettingsSets::ResetItem& item : SettingsSets::resetItems()) {
        auto* box = new QCheckBox(item.title);
        box->setObjectName(QStringLiteral("resetPart%1").arg(item.part));
        box->setProperty("resetText", item.text);   // shown in m_hint
        box->installEventFilter(this);
        const int col = (item.part & SettingsSets::kResetConfiguration) ? 0 : 1;
        grid->addWidget(box, rows[col]++, col);
        m_boxes.append({item.part, box});
        connect(box, &QCheckBox::toggled, this, &ResetConfigDialog::boxesChanged);
    }
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    right->addLayout(grid);
    m_hint = new QLabel;
    m_hint->setObjectName("resetHint");
    m_hint->setWordWrap(true);
    m_hint->setEnabled(false);   // the grey of a hint
    m_hint->setMinimumHeight(2 * fontMetrics().lineSpacing());
    right->addWidget(m_hint);
    right->addStretch();
    cols->addLayout(right, 1);
    lay->addLayout(cols, 1);

    m_backup = new QCheckBox(tr("Save a backup first (a .zip file; Settings > Restore Configuration... brings it back)"));
    m_backup->setObjectName("resetBackup");
    m_backup->setChecked(true);
    lay->addWidget(m_backup);
    auto* row = new QHBoxLayout;
    m_path = new QLineEdit(QDir::toNativeSeparators(SettingsSets::defaultBackupPath()));
    m_path->setObjectName("resetBackupPath");
    auto* browse = new QPushButton(tr("Browse..."));
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getSaveFileName(this, tr("Backup"), QDir::fromNativeSeparators(m_path->text()), tr("Zip files (*.zip)"));
        if (!f.isEmpty()) m_path->setText(QDir::toNativeSeparators(f));
    });
    connect(m_backup, &QCheckBox::toggled, m_path, &QWidget::setEnabled);
    connect(m_backup, &QCheckBox::toggled, browse, &QWidget::setEnabled);
    row->addWidget(m_path, 1);
    row->addWidget(browse);
    lay->addLayout(row);
    auto* buttons = new QDialogButtonBox;
    m_restartButton = buttons->addButton(tr("Reset and Restart"), QDialogButtonBox::AcceptRole);
    m_restartButton->setObjectName("resetRestart");
    m_quitButton = buttons->addButton(tr("Reset and Quit"), QDialogButtonBox::AcceptRole);
    m_quitButton->setObjectName("resetQuit");
    buttons->addButton(QDialogButtonBox::Cancel)->setDefault(true);
    connect(m_restartButton, &QPushButton::clicked, this, [this] { m_restart = true; accept(); });
    connect(m_quitButton, &QPushButton::clicked, this, [this] { m_restart = false; accept(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(buttons);

    connect(m_choices, &QListWidget::currentRowChanged, this, &ResetConfigDialog::choose);
    m_choices->setCurrentRow(0);
    setMinimumWidth(640);
}

/// The box under the mouse, or the one that got the keyboard focus: the line below the boxes says what it holds.
bool ResetConfigDialog::eventFilter(QObject* watched, QEvent* e)
{
    if (e->type() == QEvent::Enter || e->type() == QEvent::FocusIn)
        if (auto* box = qobject_cast<QCheckBox*>(watched)) m_hint->setText(box->property("resetText").toString());
    return QDialog::eventFilter(watched, e);
}

/// A choice on the left: its parts get checked (Own choice keeps the boxes as they are), and the line above
/// them says what it does.
void ResetConfigDialog::choose(int row)
{
    if (row < 0 || row >= m_choices->count()) return;
    if (m_choices->currentRow() != row) { m_choices->setCurrentRow(row); return; }   // comes back here
    static const char* const about[] = {
        QT_TRANSLATE_NOOP("ResetConfigDialog", "Directory Maestro's settings go back to the built-in ones: every layout, the settings "
                                               "sets, the last session and what it remembers. Your scripts, SFTP bookmarks and saved "
                                               "passwords stay: they are not part of the configuration."),
        QT_TRANSLATE_NOOP("ResetConfigDialog", "Only the layout in use gets the built-in settings: Preferences, toolbars, menus, keys "
                                               "and its window arrangement. Everything else stays."),
        QT_TRANSLATE_NOOP("ResetConfigDialog", "As if Directory Maestro had just been installed: the whole configuration folder goes, "
                                               "with scripts, SFTP bookmarks and saved passwords."),
        QT_TRANSLATE_NOOP("ResetConfigDialog", "Only what is checked below is reset."),
    };
    m_about->setText(tr(about[qMin(row, 3)]));
    const int parts = m_choices->item(row)->data(Qt::UserRole).toInt();
    if (parts >= 0) setParts(parts);
    else boxesChanged();
}

/// Checks exactly the boxes of `parts` (SettingsSets::ResetPart flags); the choice on the left follows.
void ResetConfigDialog::setParts(int parts)
{
    for (const auto& [part, box] : std::as_const(m_boxes)) {
        const QSignalBlocker b(box);
        box->setChecked(parts & part);
    }
    boxesChanged();
}

/// The boxes changed: the choice that has exactly these parts is selected (else Own choice), and the reset
/// buttons work only with something checked.
void ResetConfigDialog::boxesChanged()
{
    const int now = parts();
    int match = m_choices->count() - 1;   // Own choice
    for (int r = 0; r + 1 < m_choices->count(); ++r)
        if (m_choices->item(r)->data(Qt::UserRole).toInt() == now) { match = r; break; }
    if (match != m_choices->currentRow()) {
        const QSignalBlocker b(m_choices);
        m_choices->setCurrentRow(match);
        choose(match);   // its line; Own choice leaves the boxes alone
        return;
    }
    m_restartButton->setEnabled(now != 0);
    m_quitButton->setEnabled(now != 0);
}

/// The parts checked (SettingsSets::ResetPart flags).
int ResetConfigDialog::parts() const
{
    int p = 0;
    for (const auto& [part, box] : m_boxes)
        if (box->isChecked()) p |= part;
    return p;
}

/// The row chosen on the left: 0 all configuration, 1 only the layout in use, 2 everything, 3 own choice.
int ResetConfigDialog::choice() const { return m_choices->currentRow(); }

/// Whether a backup is to be saved first.
bool ResetConfigDialog::backup() const { return m_backup->isChecked(); }
/// Where the backup goes.
QString ResetConfigDialog::backupPath() const { return QDir::fromNativeSeparators(m_path->text().trimmed()); }
