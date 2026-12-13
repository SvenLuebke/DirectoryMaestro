#pragma once
#include <QDateTime>
#include <QObject>
#include <QString>

// Subversion information for the file display's SVN columns. Windows has no shell columns for SVN
// (TortoiseSVN dropped them; the "Last change ..." columns of Windows 11 are for Git only), so it
// comes from svn itself: one "svn status --xml -v --depth immediates <folder>" per folder, run in the
// background (no console window), the result kept for a few seconds. Only folders inside a working
// copy (a ".svn" folder in them or above) are asked; svn.exe is looked for on the PATH and in the
// usual TortoiseSVN folders. Without it the columns stay empty.
namespace SvnStatus {

struct Entry {
    QString item;              // svn's word: normal, modified, added, deleted, unversioned, missing, ...
    bool propsModified = false;
    qint64 revision = -1;      // of the working copy item (-1: none, e.g. unversioned)
    qint64 lastRevision = -1;  // last change (commit revision)
    QString author;            // of the last change
    QDateTime date;            // of the last change (local time)
};

// The entry for a file or folder (from its parent folder's status). False while it is not known yet
// (asked in the background: changed() follows) or when the item is not in a working copy.
bool lookup(const QString& path, Entry* out);
QString statusText(const Entry& e);   // "Normal", "Modified", "Unversioned", ... (translated)
QString program();                    // svn.exe in use ("" if there is none)
void setProgram(const QString& exe);  // tests: another svn (empty: look for it again)
void clear();                         // forget every result (they are asked for again)

class Notifier : public QObject
{
    Q_OBJECT
signals:
    void changed(const QString& folder);   // new results for the items of this folder
};
Notifier* notifier();

}
