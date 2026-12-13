#pragma once
#include <QDateTime>
#include <QList>
#include <QMutex>
#include <QString>
#include <functional>
#include <memory>
#include <optional>

// Remote folders over SFTP (SSH). A remote path is written as a URL:
//     sftp://user@host:port/absolute/path        (user and port are optional)
// Everything else in Directory Maestro passes these strings around like local paths; the helpers here
// split and join them. The connection itself needs libssh; without it (DIRMAESTRO_SFTP not
// defined) the helpers still work and connecting reports that the build has no SFTP support.
namespace Remote {

bool available();                       // built with libssh
bool isRemote(const QString& path);     // starts with sftp://

struct Location {
    QString user;    // empty: from ~/.ssh/config, else the local user name
    QString host;
    int port = 0;    // 0: from ~/.ssh/config, else 22
    QString path;    // absolute, "/" separated; empty = the user's home folder

    bool isValid() const { return !host.isEmpty(); }
    static Location parse(const QString& url);   // invalid Location if it is not an sftp URL
    QString url() const;                         // sftp://user@host:port/path
    QString url(const QString& otherPath) const; // same server, other path
    QString key() const;                         // user@host:port, identifies the server
    QString display() const;                     // user@host (no port 22), for titles
};

QString parentOf(const QString& url);            // "" at the server's root folder
QString join(const QString& dirUrl, const QString& name);
QString fileName(const QString& url);            // last part of the path; the host at the root
bool sameServer(const QString& a, const QString& b);

struct Entry {
    QString name;
    QString path;              // find results: the full local path (name is its file name); else empty
    QString note;              // find results: the first matching line ("12: text"), shown as a tip
    QString attr;              // find results: the local attributes (Attr column)
    QDateTime created;         // find results: the creation time
    bool isDir = false;
    bool isLink = false;       // a symbolic link (isDir/size describe its target if it could be read)
    qint64 size = 0;
    QDateTime modified, accessed;
    uint perms = 0;            // POSIX mode bits (07777)
    QString owner, group;
};
QString permString(const Entry& e);   // "drwxr-xr-x"

// Asks the person for passwords and host keys. The default one shows dialogs on the GUI thread
// (and blocks the calling worker meanwhile); tests install their own.
class Prompter
{
public:
    virtual ~Prompter() = default;
    // A password, passphrase or keyboard-interactive answer. nullopt = cancelled.
    virtual std::optional<QString> ask(const QString& title, const QString& prompt, bool secret) = 0;
    // An unknown server (changed == false), or one whose key differs from the remembered one.
    virtual bool confirmHost(const QString& host, const QString& fingerprint, bool changed) = 0;
};
void setPrompter(std::shared_ptr<Prompter> p);   // nullptr: back to the dialogs
std::shared_ptr<Prompter> prompter();
void setDefaultPrompterFactory(std::function<std::shared_ptr<Prompter>()> f);   // the GUI's dialogs
void forgetPasswords();                          // passwords are kept in memory only, until Directory Maestro quits

// Login details for one server, from a bookmark (SftpUi.cpp; the secrets come from the system's
// credential store). Asked for on the connecting worker thread.
struct Credentials {
    QString method = QStringLiteral("auto");   // "auto": agent and keys, then password; "key"; "password"
    QString keyFile;                           // a private key file ("key", or tried first with "auto")
    QString password, passphrase;              // "" = ask when needed
    // a password / passphrase that was typed in and worked (to save it, if the bookmark wants that)
    std::function<void(const QString& password)> passwordWorked;
    std::function<void(const QString& passphrase)> passphraseWorked;
};
using CredentialProvider = std::function<std::optional<Credentials>(const Location& loc)>;
void setCredentialProvider(CredentialProvider p);
void rememberPassword(const Location& loc, const QString& password);   // tried first (memory only)
void setKnownHostsFile(const QString& file);     // tests: "" = ~/.ssh/known_hosts
void setSshConfigFile(const QString& file);      // tests: "" = ~/.ssh/config; "-" = none

// An open file on the server (read or write).
class File
{
public:
    virtual ~File() = default;
    virtual qint64 read(char* buf, qint64 max) = 0;          // 0 = end, -1 = error
    virtual qint64 write(const char* buf, qint64 n) = 0;
    virtual bool close() = 0;
};

// One SSH session with its SFTP channel. All calls are blocking: run them on a worker thread.
// A connection serializes its calls with a mutex, so one shared connection may be used from
// several workers; file transfers use a connection of their own (open()) so browsing stays quick.
class Connection
{
public:
    ~Connection();

    // The shared connection to loc's server; connects (and asks for passwords) the first time.
    static std::shared_ptr<Connection> shared(const Location& loc, QString* err);
    // A new private connection (for a job).
    static std::shared_ptr<Connection> open(const Location& loc, QString* err);
    static void dropShared(const Location& loc);
    // The shared connection if one is open already (never connects or asks): path completion.
    static std::shared_ptr<Connection> existing(const Location& loc);   // after a broken connection: reconnect next time

    QString home();                                 // the login folder (absolute)
    bool list(const QString& path, QList<Entry>* out, QString* err, const std::function<bool()>& cancelled = {});
    std::optional<Entry> stat(const QString& path, QString* err = nullptr);    // follows links
    std::optional<Entry> lstat(const QString& path, QString* err = nullptr);   // the link itself
    bool mkdir(const QString& path, QString* err = nullptr, uint mode = 0755);
    bool rename(const QString& from, const QString& to, QString* err = nullptr);
    bool removeFile(const QString& path, QString* err = nullptr);
    bool removeDir(const QString& path, QString* err = nullptr);
    bool setTimes(const QString& path, const QDateTime& modified, QString* err = nullptr);
    bool setPerms(const QString& path, uint mode, QString* err = nullptr);
    QString readLink(const QString& path, QString* err = nullptr);
    bool symlink(const QString& target, const QString& linkPath, QString* err = nullptr);
    std::unique_ptr<File> openFile(const QString& path, bool write, QString* err = nullptr, uint mode = 0644);
    bool freeSpace(const QString& path, qint64* freeBytes, qint64* totalBytes);
    bool isAlive();
    QString lastError() const;

    struct Impl;
private:
    Connection() = default;
    bool connectTo(const Location& loc, QString* err);
    QString sftpError(const QString& what);

    std::unique_ptr<Impl> d;
    friend class SftpFile;
};

} // namespace Remote
