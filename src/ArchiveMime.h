#pragma once
// Drag data for items inside an archive.
//
// Directory Maestro's own panes read the archive paths from a private format and copy them out with a job.
// Every other program (Explorer, the desktop, a file manager, an editor) asks for "text/uri-list":
// only then are the items extracted to a temporary folder, and the URLs of those files are handed over.
#include <QMimeData>
#include <QStringList>
#include <QUrl>

class ArchiveMimeData : public QMimeData
{
    Q_OBJECT
public:
    static const char* const kFormat;   // "application/x-dirmaestro-archive-paths"

    explicit ArchiveMimeData(const QStringList& paths);
    ~ArchiveMimeData() override;

    QStringList archivePaths() const { return m_paths; }
    bool extracted() const { return m_done; }
    QStringList errors() const { return m_errors; }

    QStringList formats() const override;
    bool hasFormat(const QString& mimeType) const override;

    // the archive paths carried by any drag (also one from another Directory Maestro process); empty if none
    static QStringList pathsIn(const QMimeData* mime);
    // where dragged items are unpacked; folders older than a day are removed on the next drag
    static QString tempRoot();

protected:
    QVariant retrieveData(const QString& mimeType, QMetaType type) const override;

private:
    QList<QUrl> extractedUrls() const;   // extracts on first use

    QStringList m_paths;
    mutable bool m_done = false;
    mutable QList<QUrl> m_urls;
    mutable QStringList m_errors;
};
