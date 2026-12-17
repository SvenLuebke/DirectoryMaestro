#pragma once
#include <QFrame>
#include <QMenu>
#include <QList>
#include <QPointer>

class QHBoxLayout;
class QMenu;
class QToolButton;

// Explorer-style path display above a file list: one button per folder of the path, each followed by
// an arrow. The arrow opens a menu of that folder's subfolders (read on a worker thread); a folder
// button goes there. Clicking the free space to the right asks for the text field (editRequested).
// Paths that do not fit lose their leftmost folders into a "«" menu.
class PathBar : public QFrame
{
    Q_OBJECT
public:
    explicit PathBar(QWidget* parent = nullptr);
    void setPath(const QString& path);
    QString path() const { return m_path; }
    void setShowHidden(bool on) { m_showHidden = on; }
    QMenu* openMenu() const { return m_menu; }   // the arrow menu that is open (tests)
    void openFolderMenu(const QString& folder, QWidget* below);   // what an arrow does

    // "/a/b" -> ("/", "/"), ("a", "/a"), ("b", "/a/b"); "C:/x" -> ("C:", "C:/"), ("x", "C:/x");
    // "//srv/share/x" -> ("\\srv\share", "//srv/share"), ("x", ...). Labels use native separators.
    struct Segment { QString label, path; };
    static QList<Segment> segments(const QString& path);
    static QIcon historyIcon(const QPalette& pal);

signals:
    void navigateRequested(const QString& path);
    void editRequested();
    void historyRequested();       // the arrow at the right end: the folders visited lately
    void menuShown(QMenu* menu);   // an arrow menu opened (after its folder was read)

protected:
    void mousePressEvent(QMouseEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;

private:
    void rebuild();
    void fitWidth();

    QString m_path;
    bool m_showHidden = false;
    QHBoxLayout* m_lay;
    QToolButton* m_overflow;
    QToolButton* m_history;
    QList<QPair<QToolButton*, QToolButton*>> m_crumbs;   // (folder, arrow) per segment
    QList<Segment> m_segments;
    QPointer<QMenu> m_menu;
    int m_menuGen = 0;
};
