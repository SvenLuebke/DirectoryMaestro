#pragma once
#include <QDialog>
#include <QList>
#include <QString>
#include <functional>
#include <optional>

class Window;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QSpinBox;
class QWidget;

// The GUI side of remote folders: password / host key dialogs, SFTP bookmarks with their login
// details, the bookmark menu (command nav.serverBookmarks) and the "SFTP Bookmarks" dialog
// (command nav.connect).
namespace RemoteUi {

void install();            // password and host key questions as dialogs; logins from bookmarks
void registerCommands();   // nav.connect {"url": ...} / {"bookmark": name}, nav.serverBookmarks

// configDir()/servers.json. Passwords and passphrases are not in it: they are in the system's
// credential store (Secrets.h) under "sftp/<id>/password" and "sftp/<id>/passphrase".
struct Bookmark {
    QString name, url;                        // url: sftp://user@host:port/start folder
    QString id;                               // stable, for the saved secrets
    QString auth = QStringLiteral("auto");    // "auto" (agent and keys, then password), "password", "key"
    QString keyFile;                          // private key file
    bool savePassword = false, savePassphrase = false;
};
QList<Bookmark> bookmarks();
bool saveBookmarks(const QList<Bookmark>& list);
std::optional<Bookmark> bookmarkFor(const QString& url);   // the one for that server (user, host, port)
QString secretKey(const Bookmark& b, const QString& what);  // "sftp/<id>/password"
// typed into the dialog without saving: kept in memory until Directory Maestro quits
void setSessionSecret(const QString& id, const QString& what, const QString& secret);

// The menu of the bookmark button: one entry per bookmark, then "Edit SFTP Bookmarks...".
QMenu* bookmarkMenu(Window* l, QWidget* parent);
void addBookmarkEntries(QMenu* m, Window* l);   // the bookmarks alone
// One action per bookmark (or a disabled "none yet" entry), for toolbar menus ("serverBookmarks" item).
QList<class QAction*> bookmarkActions(Window* l, QObject* parent);
void setMenuTestHook(std::function<void(QMenu*)> hook);   // tests: instead of exec()

} // namespace RemoteUi

class ConnectDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ConnectDialog(QWidget* parent = nullptr);
    QString url() const;            // sftp://user@host:port/folder from the fields
    void setUrl(const QString& url);
    RemoteUi::Bookmark bookmark() const;   // the fields (id of the bookmark shown, if any)
    bool selectBookmark(const QString& name);

private:
    void fillList();
    void showBookmark(int row);
    void saveBookmark();
    void deleteBookmark();
    void newBookmark();
    void updateAuthFields();
    void applySecrets(const RemoteUi::Bookmark& b);   // the password fields: save, forget or keep

    QListWidget* m_list;
    QLineEdit *m_name, *m_host, *m_user, *m_folder;
    QSpinBox* m_port;
    QComboBox* m_auth;
    QLineEdit *m_password, *m_keyFile, *m_passphrase;
    QCheckBox *m_savePassword, *m_savePassphrase;
    QWidget* m_keyRow;
    QLabel* m_storeNote;
    QString m_id;                   // the bookmark being edited ("" = new)
};
