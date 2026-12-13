#pragma once
// "Item already exists": the item being copied / moved and the one already in the destination one
// above the other in a table (size, modified, type, folder), with what differs marked, and the choices:
// Overwrite, Overwrite if Newer, Keep Both, Skip, Cancel Job; "for all remaining conflicts" makes the
// answer hold for the rest of the job.
#include "Job.h"

#include <QDateTime>
#include <QDialog>
#include <QPixmap>

class QCheckBox;
class QFrame;
class QLabel;

class ConflictDialog : public QDialog
{
    Q_OBJECT
public:
    struct Info {
        QString path, name, folder, type;
        bool known = false;    // size and date are known (not for items on a server)
        bool isDir = false;
        qint64 size = -1;
        QDateTime modified;
        int children = -1;     // folders: items directly inside
        QPixmap preview;       // picture files: a small preview; else empty (the icon is used)
    };
    static Info describe(const QString& path);   // local, sftp:// (name only) or inside an archive

    ConflictDialog(const QString& src, const QString& dst, QWidget* parent = nullptr);
    Job::Conflict answer() const { return m_answer; }
    QString summary() const;     // the comparison line ("The item being copied is newer and larger.")
    // the items as one table, a row each (title, [preview or icon], [name], size, modified, [type], folder; iconSize 0: no picture), so
    // every value sits above its counterpart; what differs from `other` is marked ("newer", "larger").
    // Cells are named <id><Column>: "sourceSize", "targetFolder", "oldModified", ...
    struct Row { const Info* info; const Info* other; QString title; QString id; };
    static QFrame* compareTable(const QList<Row>& rows, bool withName, bool withType, int iconSize, const QString& objectName);

private:
    void choose(Job::Conflict one, Job::Conflict all);

    Info m_src, m_dst;
    QCheckBox* m_all;
    Job::Conflict m_answer = Job::Abort;
};

// Renaming onto a name that is taken: the old file (the one already called that) and the new file (the
// one being renamed) one above the other, and the choices: Overwrite (asked a second time: the old file
// goes to the trash), Change Name (back to the name editor with the name typed), Cancel.
class RenameConflictDialog : public QDialog
{
    Q_OBJECT
public:
    enum Answer { Cancel, Overwrite, ChangeName };
    RenameConflictDialog(const QString& src, const QString& existing, QWidget* parent = nullptr);
    Answer answer() const { return m_answer; }
    bool canOverwrite() const { return m_canOverwrite; }   // not when a folder is involved
    static QString confirmText(const QString& name);       // the second question

private:
    Answer m_answer = Cancel;
    bool m_canOverwrite = true;
};
