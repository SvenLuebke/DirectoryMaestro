// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ConflictDialog.h"
#include "Archive.h"
#include "ElidedLabel.h"
#include "Sftp.h"

#include <QCheckBox>
#include <QDir>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

static constexpr int kPreview = 96;

ConflictDialog::Info ConflictDialog::describe(const QString& path)
{
    Info i;
    i.path = path;
    QString arc, inner;
    if (Archive::split(path, &arc, &inner) && !inner.isEmpty()) {
        i.name = Vfs::fileName(path);
        i.folder = QDir::toNativeSeparators(Vfs::parentOf(path));
        QList<Archive::Item> items;
        QString err;
        if (Archive::items(arc, inner, &items, &err) && !items.isEmpty()) {
            const Archive::Item& it = items.first();
            i.known = true;
            i.isDir = it.isDir;
            i.size = it.isDir ? -1 : it.size;
            i.modified = it.modified;
            if (it.isDir) {
                i.children = 0;
                const QString prefix = it.path + '/';
                for (const Archive::Item& c : std::as_const(items))
                    if (c.path.startsWith(prefix) && !c.path.mid(prefix.size()).contains('/')) ++i.children;
            }
        }
    } else if (Remote::isRemote(path)) {   // nothing is read from the server here (the dialog must not wait)
        i.name = Remote::fileName(path);
        i.folder = Remote::parentOf(path);
    } else {
        const QFileInfo fi(path);
        i.name = fi.fileName();
        i.folder = QDir::toNativeSeparators(fi.absolutePath());
        i.known = fi.exists() || fi.isSymLink();
        i.isDir = fi.isDir();
        i.size = i.isDir ? -1 : fi.size();
        i.modified = fi.lastModified();
        if (i.isDir) i.children = int(QDir(path).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System).size());
        else if (QImageReader(path).canRead()) {
            QImageReader r(path);
            const QSize s = r.size();
            if (s.isValid() && qint64(s.width()) * s.height() <= 40'000'000) {
                r.setScaledSize(s.scaled(kPreview, kPreview, Qt::KeepAspectRatio));
                const QImage img = r.read();
                if (!img.isNull()) i.preview = QPixmap::fromImage(img);
            }
        }
    }
    return i;
}

ConflictDialog::ConflictDialog(const QString& src, const QString& dst, QWidget* parent)
    : QDialog(parent), m_src(describe(src)), m_dst(describe(dst))
{
    setObjectName("conflictDialog");
    setWindowTitle(tr("Item already exists"));
    auto* root = new QVBoxLayout(this);

    auto* head = new QLabel(tr("<b>%1</b> already exists in <b>%2</b>.")
                                .arg(m_dst.name.toHtmlEscaped(), m_dst.folder.toHtmlEscaped()));
    head->setWordWrap(true);
    head->setTextFormat(Qt::RichText);
    root->addWidget(head);

    // one table: the item already there on the left, the new one on the right, each value beside its counterpart
    root->addWidget(compareTable({{&m_dst, &m_src, tr("Existing"), "target"}, {&m_src, &m_dst, tr("New file"), "source"}},
                                 false, 0, "conflictTable"));

    auto* sum = new QLabel(summary());
    sum->setObjectName("conflictSummary");
    sum->setWordWrap(true);
    root->addWidget(sum);

    m_all = new QCheckBox(tr("Do this for all remaining conflicts of this job"));
    m_all->setObjectName("conflictAll");
    root->addWidget(m_all);

    auto* buttons = new QHBoxLayout;
    auto add = [&](const QString& text, const char* name, const QString& tip, Job::Conflict one, Job::Conflict all) {
        auto* b = new QPushButton(text);
        b->setObjectName(name);
        b->setToolTip(tip);
        b->setAutoDefault(false);
        connect(b, &QPushButton::clicked, this, [this, one, all] { choose(one, all); });
        buttons->addWidget(b);
        return b;
    };
    add(tr("Overwrite"), "conflictOverwrite", tr("Replace the item that is there"), Job::Overwrite, Job::OverwriteAll);
    add(tr("Overwrite if Newer"), "conflictNewer",
        tr("Replace it only if the item being copied is newer; otherwise skip it"), Job::OverwriteNewer, Job::OverwriteNewerAll);
    add(tr("Keep Both"), "conflictKeepBoth", tr("Copy it under a new name, such as \"name (copy).ext\""), Job::KeepBoth, Job::KeepBothAll);
    QPushButton* skip = add(tr("Skip"), "conflictSkip", tr("Leave both as they are"), Job::Skip, Job::SkipAll);
    buttons->addStretch(1);
    add(tr("Cancel Job"), "conflictCancel", tr("Stop the whole job"), Job::Abort, Job::Abort);
    root->addLayout(buttons);
    setMinimumWidth(qMax(640, sizeHint().width()));
    skip->setDefault(true);   // the safe answer for Enter
    skip->setFocus();
}


/// The items side by side, a column each (`rows` in order, left to right: the one already there first), a row
/// per property: [picture], [name], size in bytes (the number alone; "3 items" for a folder, "on the server"),
/// modification date; column 0 names the rows ("Size (bytes)", "Modification date"). What differs from the
/// other item is marked ("newer", "larger"). withName: a row for the names (only when they differ, as when
/// renaming; the copy conflict has the same name on both sides, said in the line above the table).
/// Cells are named `<id><Property>`: "sourceSize", "oldName", "targetModified"; the column titles `<id>Title`. Used by ConflictDialog and RenameConflictDialog; iconSize 0: no picture row.
/// Example: compareTable({{&dst, &src, tr("Existing"), "target"}, {&src, &dst, tr("New file"), "source"}}, false, 0, "conflictTable")
QFrame* ConflictDialog::compareTable(const QList<Row>& rows, bool withName, int iconSize, const QString& objectName)
{
    auto* frame = new QFrame;
    frame->setObjectName(objectName);
    frame->setFrameShape(QFrame::StyledPanel);
    auto* g = new QGridLayout(frame);
    g->setHorizontalSpacing(16);
    g->setVerticalSpacing(4);
    const QLocale loc;
    auto place = [&](QLabel* c, int row, int col, const QString& name, Qt::Alignment align) {
        c->setObjectName(name);
        c->setTextInteractionFlags(Qt::TextSelectableByMouse);
        g->addWidget(c, row, col, align | Qt::AlignVCenter);
        return c;
    };
    auto cell = [&](int row, int col, const QString& html, const QString& name, Qt::Alignment align = Qt::AlignLeft) {
        auto* c = new QLabel(html);
        c->setTextFormat(Qt::RichText);
        return place(c, row, col, name, align);
    };
    // rows: titles, [picture], [name], size, date; column 0 says what the row holds
    int next = 1;
    const int rPic = iconSize > 0 ? next++ : -1;
    const int rName = withName ? next++ : -1;
    const int rSize = next++, rDate = next++;
    auto head = [&](int row, const QString& text) {
        cell(row, 0, text.toHtmlEscaped(), QStringLiteral("rowName"));   // the normal text colour: a grey ("mid") hardly shows
    };
    if (withName) head(rName, tr("Name"));
    head(rSize, tr("Size (bytes)"));
    head(rDate, tr("Modification date"));
    auto mark = [](const QString& value, const QString& m) {
        return value.toHtmlEscaped() + (m.isEmpty() ? QString() : QStringLiteral(" <b>(%1)</b>").arg(m.toHtmlEscaped()));
    };
    int col = 1;
    for (const Row& r : rows) {
        const Info& i = *r.info;
        const Info& other = *r.other;
        cell(0, col, QStringLiteral("<b>%1</b>").arg(r.title.toHtmlEscaped()), r.id + "Title");
        if (rPic >= 0) {
            auto* pic = new QLabel;
            pic->setObjectName(r.id + "Icon");
            pic->setFixedSize(iconSize + 4, iconSize + 4);
            pic->setAlignment(Qt::AlignCenter);
            if (!i.preview.isNull()) pic->setPixmap(i.preview.scaled(iconSize, iconSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            else {
                QFileIconProvider icons;
                const QIcon icon = i.isDir ? icons.icon(QFileIconProvider::Folder)
                                 : (!Remote::isRemote(i.path) && QFileInfo::exists(i.path)) ? icons.icon(QFileInfo(i.path))
                                                                                             : icons.icon(QFileIconProvider::File);
                pic->setPixmap(icon.pixmap(qMin(iconSize, 48), qMin(iconSize, 48)));
            }
            g->addWidget(pic, rPic, col, Qt::AlignLeft);
        }
        // the name takes the width the column gets (both columns get the same), not the one of its text
        if (withName) place(new ElidedLabel(i.name, Qt::ElideMiddle), rName, col, r.id + "Name", Qt::AlignLeft);
        QString size, sizeMark;
        if (!i.known) size = tr("on the server");
        else if (i.isDir) size = tr("%n item(s)", nullptr, qMax(0, i.children));
        else if (i.size >= 0) {
            size = loc.toString(i.size);   // the unit is in the row's name
            if (other.known && !other.isDir && other.size >= 0)
                sizeMark = i.size > other.size ? tr("larger") : i.size < other.size ? tr("smaller") : QString();
        }
        cell(rSize, col, mark(size, sizeMark), r.id + "Size");
        QString date, dateMark;
        if (i.known && i.modified.isValid()) {
            date = loc.toString(i.modified, loc.dateFormat(QLocale::ShortFormat) + QStringLiteral(" HH:mm:ss"));
            if (other.known && other.modified.isValid()) {
                const qint64 d = other.modified.msecsTo(i.modified);
                dateMark = d > 2000 ? tr("newer") : d < -2000 ? tr("older") : QString();
            }
        }
        cell(rDate, col, mark(date, dateMark), r.id + "Modified");
        g->setColumnStretch(col, 1);
        g->setColumnMinimumWidth(col, 240);
        ++col;
    }
    return frame;
}

QString ConflictDialog::summary() const
{
    if (!m_src.known || !m_dst.known) return tr("The item on the server is not compared.");
    if (m_src.isDir != m_dst.isDir)
        return m_src.isDir ? tr("A folder is being copied onto a file.") : tr("A file is being copied onto a folder.");
    if (m_src.isDir) return tr("Both are folders.");
    const qint64 d = (m_src.modified.isValid() && m_dst.modified.isValid()) ? m_dst.modified.msecsTo(m_src.modified) : 0;
    const bool sameSize = m_src.size == m_dst.size;
    if (sameSize && qAbs(d) <= 2000) return tr("Both have the same size and date: probably the same file.");
    QString age = d > 2000 ? tr("newer") : d < -2000 ? tr("older") : tr("the same age");
    QString size = sameSize ? tr("the same size") : m_src.size > m_dst.size ? tr("larger") : tr("smaller");
    return tr("The item being copied is %1 and %2.").arg(age, size);
}

void ConflictDialog::choose(Job::Conflict one, Job::Conflict all)
{
    m_answer = m_all->isChecked() ? all : one;
    if (m_answer == Job::Abort) reject();
    else accept();
}

// ------------------------------------------------------------------ rename onto a taken name

QString RenameConflictDialog::confirmText(const QString& name)
{
    return tr("Really overwrite \"%1\"?").arg(name);
}

RenameConflictDialog::RenameConflictDialog(const QString& src, const QString& existing, QWidget* parent)
    : QDialog(parent)
{
    setObjectName("renameConflictDialog");
    setWindowTitle(tr("Name already exists"));
    const ConflictDialog::Info oldFile = ConflictDialog::describe(existing);
    const ConflictDialog::Info newFile = ConflictDialog::describe(src);
    auto* root = new QVBoxLayout(this);
    auto* head = new QLabel(tr("<b>%1</b> already exists in <b>%2</b>.")
                                .arg(oldFile.name.toHtmlEscaped(), oldFile.folder.toHtmlEscaped()));
    head->setWordWrap(true);
    head->setTextFormat(Qt::RichText);
    root->addWidget(head);

    root->addWidget(ConflictDialog::compareTable({{&oldFile, &newFile, tr("Old file"), "old"}, {&newFile, &oldFile, tr("New file"), "new"}},
                                                 true, 0, "renameTable"));
    auto* note = new QLabel(tr("The new file is \"%1\", being renamed to \"%2\". Overwriting replaces the old file.")
                                .arg(newFile.name, oldFile.name));
    note->setObjectName("renameNote");
    note->setWordWrap(true);
    root->addWidget(note);

    m_canOverwrite = !oldFile.isDir && !newFile.isDir;
    auto* buttons = new QHBoxLayout;
    auto* over = new QPushButton(tr("Overwrite..."));
    over->setObjectName("renameOverwrite");
    over->setAutoDefault(false);
    over->setEnabled(m_canOverwrite);
    over->setToolTip(m_canOverwrite ? tr("Replace the old file; it goes to the trash")
                                    : tr("A folder cannot be overwritten by renaming"));
    auto* change = new QPushButton(tr("Change Name"));
    change->setObjectName("renameChange");
    change->setToolTip(tr("Back to the name, as you typed it"));
    auto* cancel = new QPushButton(tr("Cancel"));
    cancel->setObjectName("renameCancel");
    cancel->setToolTip(tr("Keep the old name"));
    buttons->addWidget(over);
    buttons->addStretch(1);
    buttons->addWidget(change);
    buttons->addWidget(cancel);
    root->addLayout(buttons);

    connect(over, &QPushButton::clicked, this, [this, oldFile] {
        // overwriting loses the old file: asked again, No is the default
        QMessageBox box(QMessageBox::Warning, tr("Overwrite"), confirmText(oldFile.name),
                        QMessageBox::Yes | QMessageBox::No, this);
        box.setObjectName("confirmOverwrite");
        box.setInformativeText(tr("The old file goes to the trash."));
        box.setDefaultButton(QMessageBox::No);
        if (box.exec() != QMessageBox::Yes) return;
        m_answer = Overwrite;
        accept();
    });
    connect(change, &QPushButton::clicked, this, [this] { m_answer = ChangeName; accept(); });
    connect(cancel, &QPushButton::clicked, this, [this] { m_answer = Cancel; reject(); });
    setMinimumWidth(qMax(520, sizeHint().width()));
    change->setDefault(true);   // Enter: back to the name, nothing is lost
    change->setFocus();
}
