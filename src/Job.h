// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QDateTime>
#include <QElapsedTimer>
#include <QMutex>
#include <QObject>
#include <QStringList>
#include <atomic>
#include <functional>
#include <memory>
#include <QHash>
#include <QSet>

namespace Remote { class Connection; }

// One file operation (copy / move / delete). run() executes on a worker thread;
// everything the GUI reads is either atomic or mutex-protected.
class Job : public QObject
{
    Q_OBJECT
public:
    enum Type { Copy, Move, Delete };
    enum State { Queued, Scanning, Running, Done, Failed, Cancelled };
    // "...All" answers hold for the rest of the job. OverwriteNewer: replaced only when the item being
    // copied is newer than the one that is there, otherwise skipped.
    enum Conflict { Overwrite, OverwriteAll, Skip, SkipAll, KeepBoth, Abort, KeepBothAll, OverwriteNewer, OverwriteNewerAll };
    using Resolver = std::function<Conflict(const QString& src, const QString& dst)>;

    Job(Type type, const QStringList& sources, const QString& destDir = {},
        bool toTrash = true, QObject* parent = nullptr);

    Type type() const { return m_type; }
    QStringList sources() const { return m_sources; }
    QString destination() const { return m_dest; }
    State state() const { return State(m_state.load()); }
    bool isFinished() const { return state() >= Done; }
    QString title() const;
    QString verb() const;    // "Copy", "Move", "Trash" or "Delete"
    static QString verb(Type type, bool trash);
    QString route() const;   // what is worked on now, and where to: "Photos/2024/img.jpg -> D:/Backup"
    QString currentShort() const;   // the file being worked on, without what title() says already
    qint64 done() const { return m_done.load(); }
    qint64 total() const { return m_total.load(); }
    // the file being copied now: bytes done of its size (size 0: no file of its own, e.g. unpacking an
    // archive, which reports only the whole); manyFiles: more than one file (several items or a folder)
    qint64 fileDone() const;
    qint64 fileSize() const { return m_fileSize.load(); }
    bool manyFiles() const { return m_many.load(); }
    QString currentFile() const;
    QStringList errors() const;
    // (source, where it went) of every item that was copied / moved completely (local paths; Undo)
    QList<QPair<QString, QString>> doneItems() const;
    // Undo (Preferences): files about to be overwritten go to the trash first
    static void setTrashOverwritten(bool on);
    static bool trashOverwritten();
    // The name of a copy that cannot keep its name (pasted into its own folder, "Keep both"):
    // Preferences > Jobs and Log. Each function is described at its definition in Job.cpp.
    static QString defaultCopyPattern();
    static QString normalizeCopyPattern(const QString& pattern);
    static void setCopyPattern(const QString& pattern);
    static QString copyPattern();
    static QString copyName(const QString& pattern, const QString& name, bool isDir, int n);
    QList<QPair<QString, QString>> trashedItems() const;        // Delete to the trash: (path, path in trash)
    QList<QPair<QString, QString>> overwrittenToTrash() const;  // overwritten targets: (path, path in trash)

    // Compare Folders: each source goes to its own full target path (same order as sources(); destination()
    // is then the folder they all are below), and every conflict gets the same answer without asking.
    void setTargets(const QStringList& targets) { m_targets = targets; }
    void setAnswer(Conflict answer) { m_sticky = answer; }
    QSet<QString> touchedFolders() const;
    static bool isNewer(const QDateTime& a, const QDateTime& b);

    void cancel() { m_cancel = true; }
    void run(const Resolver& resolver);   // blocking; call from a worker thread

signals:
    void changed();
    void finished();

private:
    enum class Res { Ok, Partial, Cancelled };   // Partial: something skipped or failed
    enum class Act { Proceed, Skip, Abort };

    Res copyEntry(const QString& src, const QString& dst);
    Res copyFile(const QString& src, QString dst);
    Res copySymlink(const QString& src, QString dst);
    Res copyDir(const QString& src, QString dst);
    Res moveEntry(const QString& src, const QString& dst);
    void deleteEntry(const QString& path);
    // Out of an archive (read-only: nothing goes in, nothing is deleted)
    Res aCopyEntry(const QString& src, const QString& archive, const QString& inner, const QString& dst);

    // Remote (sftp://) sources or destinations. Folders are walked item by item; links are followed.
    struct Node;
    Node node(const QString& path);
    QStringList children(const QString& dir, QString* err);
    bool makeDir(const QString& path, QString* err);
    Remote::Connection* conn(const QString& url, QString* err);
    Res rCopyEntry(const QString& src, QString dst, int depth = 0);
    Res rCopyFile(const QString& src, QString dst, const Node& sn);
    Res rMoveEntry(const QString& src, const QString& dst);
    bool rRemoveTree(const QString& path, int depth = 0);
    qint64 rSize(const QString& path, int depth = 0);
    qint64 rCount(const QString& path, int depth = 0);
    QString uniqueAny(const QString& path);

    Act handleConflict(const QString& src, QString& dst);
    Act decideConflict(const QString& src, QString& dst);
    Act resolveConflict(const QString& src, QString& dst);
    QDateTime modifiedOf(const QString& path);   // local, sftp:// or inside an archive
    void logItem(const QString& action, const QString& src, const QString& dst, Res r, int errorsBefore);
    qint64 entrySize(const QString& path) const;
    qint64 entryCount(const QString& path) const;
    void collectTree(const QString& path, QStringList* leaves, QStringList* folders) const;
    bool removeTree(const QString& path);
    void fail(const QString& path, const QString& msg);
    void setCurrent(const QString& p);
    QString itemsText() const;
    QString destText() const;
    bool trashes() const;
    void setState(State s) { m_state = s; touch(true); }
    void addDone(qint64 n) { m_done += n; touch(); }
    void beginFile(qint64 size);   // a file starts: its progress counts from here
    void touch(bool force = false);

    Type m_type;
    QStringList m_sources;
    QString m_dest;
    QStringList m_targets;   // setTargets; empty: destination folder + the source's name
    bool m_toTrash;

    std::atomic<int> m_state{Queued};
    std::atomic<qint64> m_done{0}, m_total{0};
    std::atomic<qint64> m_fileStart{0}, m_fileSize{0};   // m_done when the current file started, its size
    std::atomic<bool> m_many{false};
    std::atomic<bool> m_cancel{false};
    mutable QMutex m_mutex;
    QList<QPair<QString, QString>> m_doneItems;
    QHash<QString, QString> m_finalDst;   // worker only: target -> the name it got (keep both)
    QSet<QString> m_overwrote;            // worker only: targets that were there already
    QHash<QString, QString> m_overwriteTrash;   // overwritten target -> where it is in the trash (m_mutex)
    QList<QPair<QString, QString>> m_trashed;  // deleted to the trash (m_mutex)
    QString m_current;
    QStringList m_errors;

    Resolver m_resolver;
    int m_sticky = -1;   // remembered "all" decision (Overwrite or Skip), else -1
    QElapsedTimer m_timer;
    QHash<QString, std::shared_ptr<Remote::Connection>> m_conns;   // one private connection per server
};
