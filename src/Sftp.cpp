// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Messages.h"
#include "Sftp.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QMutexLocker>
#include <QThread>

// ======================================================================= paths (always built)

namespace Remote {

static const QLatin1String kScheme("sftp://");

/// Whether path is a server path. Example: isRemote("sftp://me@host/home") is true
bool isRemote(const QString& path) { return path.startsWith(kScheme, Qt::CaseInsensitive); }

/// The parts of url (\ taken as /, the path cleaned); an invalid Location if it is not an sftp URL.
/// Example: parse("sftp://me@host:2222/srv/x").port == 2222
Location Location::parse(const QString& urlIn)
{
    Location l;
    QString url = urlIn.trimmed();
    if (!isRemote(url)) return l;
    url.replace('\\', '/');
    QString rest = url.mid(kScheme.size());
    const int slash = rest.indexOf('/');
    QString auth = slash < 0 ? rest : rest.left(slash);
    QString path = slash < 0 ? QString() : rest.mid(slash);
    const int at = auth.lastIndexOf('@');
    if (at >= 0) { l.user = auth.left(at); auth = auth.mid(at + 1); }
    if (auth.startsWith('[')) {   // [IPv6]:port
        const int close = auth.indexOf(']');
        if (close < 0) return {};
        l.host = auth.mid(1, close - 1);
        if (auth.mid(close + 1).startsWith(':')) l.port = auth.mid(close + 2).toInt();
    } else {
        const int colon = auth.lastIndexOf(':');
        if (colon >= 0 && auth.count(':') == 1) { l.port = auth.mid(colon + 1).toInt(); auth = auth.left(colon); }
        l.host = auth;
    }
    if (path.startsWith(QLatin1String("/~"))) path = path.mid(1);   // sftp://host/~/x -> home relative
    if (!path.isEmpty() && !path.startsWith('~')) {
        path = QDir::cleanPath(path);
        if (!path.startsWith('/')) path.prepend('/');
    } else if (path == QLatin1String("~") || path == QLatin1String("~/")) {
        path.clear();
    }
    l.path = path;
    return l;
}

/// `user@host:port`, identifies the server (connection pool)
QString Location::key() const
{
    return (user.isEmpty() ? QString() : user + '@') + host + ':' + QString::number(port);
}

/// `user@host` (port only when not 22), for titles
QString Location::display() const
{
    QString h = host.contains(':') ? '[' + host + ']' : host;
    if (port != 0 && port != 22) h += ':' + QString::number(port);
    return (user.isEmpty() ? QString() : user + '@') + h;
}

/// This location as a URL: sftp://user@host:port/path (no port when it is 22). Example: Location::parse(u).url() == u
QString Location::url() const { return url(path); }

/// A URL of the same server with another path p. Example: loc.url("/srv/x") == "sftp://me@host/srv/x"
QString Location::url(const QString& p) const
{
    QString out = kScheme + display();
    if (!p.isEmpty()) out += p.startsWith('/') || p.startsWith('~') ? (p.startsWith('~') ? '/' + p : p) : '/' + p;
    return out;
}

/// The folder above, as a URL; "" at the server's root folder. Example: parentOf("sftp://h/a/b") == "sftp://h/a"
QString parentOf(const QString& url)
{
    const Location l = Location::parse(url);
    if (!l.isValid() || l.path.isEmpty() || l.path == QLatin1String("/")) return {};
    const int s = l.path.lastIndexOf('/');
    return l.url(s <= 0 ? QStringLiteral("/") : l.path.left(s));
}

/// dirUrl + "/" + name, without a double slash. Example: join("sftp://h/a", "b") == "sftp://h/a/b"
QString join(const QString& dirUrl, const QString& name)
{
    return dirUrl.endsWith('/') ? dirUrl + name : dirUrl + '/' + name;
}

/// The last part of the path; the host at the root. Example: fileName("sftp://h/a/b.txt") == "b.txt"
QString fileName(const QString& url)
{
    const Location l = Location::parse(url);
    if (l.path.isEmpty() || l.path == QLatin1String("/")) return l.host;
    return l.path.mid(l.path.lastIndexOf('/') + 1);
}

/// Whether both are URLs of the same server (user, host and port): a move there is a rename.
bool sameServer(const QString& a, const QString& b)
{
    if (!isRemote(a) || !isRemote(b)) return false;
    return Location::parse(a).key() == Location::parse(b).key();
}

/// the permissions as ls shows them: "drwxr-xr-x" (the Attr column)
QString permString(const Entry& e)
{
    QString s;
    s += e.isLink ? 'l' : e.isDir ? 'd' : '-';
    const char* rwx = "rwxrwxrwx";
    for (int i = 0; i < 9; ++i) s += (e.perms & (0400u >> i)) ? QLatin1Char(rwx[i]) : QLatin1Char('-');
    return s;
}

// ======================================================================= prompter + settings

static QMutex g_mutex;   // guards the globals below
static std::shared_ptr<Prompter> g_prompter;
static std::function<std::shared_ptr<Prompter>()> g_defaultPrompter;   // set by the GUI (SftpUi.cpp)
static QHash<QString, QString> g_passwords;                            // key -> password (memory only)
static QString g_knownHosts, g_sshConfig;
static CredentialProvider g_credentials;

/// Remembers a password that worked for loc's server (memory only): tried first on the next login.
void rememberPassword(const Location& loc, const QString& pw) { QMutexLocker l(&g_mutex); g_passwords.insert(loc.key(), pw); }
/// Sets where login details come from (set at start by SftpUi: the bookmarks and the credential store).
void setCredentialProvider(CredentialProvider p) { QMutexLocker l(&g_mutex); g_credentials = std::move(p); }
/// The login details for loc from the credential provider; nullopt when there is none (or no bookmark fits).
static std::optional<Credentials> credentialsFor(const Location& loc)
{
    CredentialProvider p;
    { QMutexLocker l(&g_mutex); p = g_credentials; }
    return p ? p(loc) : std::nullopt;
}

/// Sets who asks for passwords and host keys: tests install their own; nullptr: back to the dialogs.
void setPrompter(std::shared_ptr<Prompter> p) { QMutexLocker l(&g_mutex); g_prompter = std::move(p); }
/// Sets how the default prompter (the GUI's dialogs) is made; set at start by SftpUi.
void setDefaultPrompterFactory(std::function<std::shared_ptr<Prompter>()> f) { QMutexLocker l(&g_mutex); g_defaultPrompter = std::move(f); }
/// The prompter in use: the dialogs unless a test set its own.
std::shared_ptr<Prompter> prompter()
{
    QMutexLocker l(&g_mutex);
    if (!g_prompter && g_defaultPrompter) g_prompter = g_defaultPrompter();
    return g_prompter;
}
/// Forgets every password and passphrase typed in (they are kept in memory only, until Directory Maestro quits).
void forgetPasswords() { QMutexLocker l(&g_mutex); g_passwords.clear(); }
/// Forgets the password typed in for loc's server (user, host and port), so the next login asks again. Used by
/// the Disconnect action (CmdRun::NavDisconnect).
void forgetPassword(const Location& loc) { QMutexLocker l(&g_mutex); g_passwords.remove(loc.key()); }
/// Tests: the known_hosts file to check host keys against ("" = ~/.ssh/known_hosts).
void setKnownHostsFile(const QString& f) { QMutexLocker l(&g_mutex); g_knownHosts = f; }
/// Tests: the ssh config file to read ("" = ~/.ssh/config; "-" = none).
void setSshConfigFile(const QString& f) { QMutexLocker l(&g_mutex); g_sshConfig = f; }

} // namespace Remote

// ======================================================================= libssh

#ifdef DIRMAESTRO_SFTP

#include <libssh/callbacks.h>
#include <libssh/libssh.h>
#include <libssh/sftp.h>

#include <fcntl.h>
#include <atomic>
#include <mutex>

namespace Remote {

/// Whether this build has SFTP: here, built with libssh, yes.
bool available() { return true; }

struct Connection::Impl {
    QMutex mutex;
    ssh_session ssh = nullptr;
    sftp_session sftp = nullptr;
    Location loc;
    QString lastError;
    QString homeDir;
    ssh_callbacks_struct callbacks{};
    std::shared_ptr<Prompter> prompter;
};

/// A path as sent to the server (UTF-8).
static QByteArray enc(const QString& path) { return path.toUtf8(); }
/// A text from libssh (UTF-8; null: "").
static QString dec(const char* s) { return s ? QString::fromUtf8(s) : QString(); }

/// The message for an SFTP status code (translated; "" for OK). Example: sftpErrorText(SSH_FX_PERMISSION_DENIED) == "permission denied"
static QString sftpErrorText(int code)
{
    switch (code) {
    case SSH_FX_OK:                  return {};
    case SSH_FX_EOF:                 return QCoreApplication::translate("Sftp", "end of file");
    case SSH_FX_NO_SUCH_FILE:        return QCoreApplication::translate("Sftp", "no such file or folder");
    case SSH_FX_PERMISSION_DENIED:   return QCoreApplication::translate("Sftp", "permission denied");
    case SSH_FX_FAILURE:             return QCoreApplication::translate("Sftp", "the server reported a failure");
    case SSH_FX_BAD_MESSAGE:         return QCoreApplication::translate("Sftp", "bad message");
    case SSH_FX_NO_CONNECTION:       return QCoreApplication::translate("Sftp", "no connection");
    case SSH_FX_CONNECTION_LOST:     return QCoreApplication::translate("Sftp", "connection lost");
    case SSH_FX_OP_UNSUPPORTED:      return QCoreApplication::translate("Sftp", "not supported by the server");
    case SSH_FX_FILE_ALREADY_EXISTS: return QCoreApplication::translate("Sftp", "already exists");
    default:                         return QCoreApplication::translate("Sftp", "error %1").arg(code);
    }
}

/// The last error of this connection as a message, "what: reason" (what = the path, usually); also kept as lastError().
QString Connection::sftpError(const QString& what)
{
    const int code = d->sftp ? sftp_get_error(d->sftp) : -1;
    QString msg = code > 0 ? sftpErrorText(code) : dec(ssh_get_error(d->ssh));
    if (msg.isEmpty()) msg = dec(ssh_get_error(d->ssh));
    d->lastError = what.isEmpty() ? msg : what + QStringLiteral(": ") + msg;
    return d->lastError;
}

/// An item of a listing from libssh's attributes: type, size, times, permissions, owner and group (from the
/// "ls -l" line or the numbers when the server sends no names).
static Entry toEntry(sftp_attributes a, const QString& name)
{
    Entry e;
    e.name = name;
    e.isDir = a->type == SSH_FILEXFER_TYPE_DIRECTORY;
    e.isLink = a->type == SSH_FILEXFER_TYPE_SYMLINK;
    e.size = qint64(a->size);
    if (a->flags & SSH_FILEXFER_ATTR_ACMODTIME) {
        e.modified = QDateTime::fromSecsSinceEpoch(qint64(a->mtime64 ? a->mtime64 : a->mtime));
        e.accessed = QDateTime::fromSecsSinceEpoch(qint64(a->atime64 ? a->atime64 : a->atime));
    }
    e.perms = a->permissions & 07777;
    e.owner = dec(a->owner);
    e.group = dec(a->group);
    // SFTP v3 (OpenSSH) has no names, only "ls -l" output: "drwxr-xr-x 2 owner group ..."
    if (e.owner.isEmpty() && a->longname) {
        const QStringList f = dec(a->longname).split(' ', Qt::SkipEmptyParts);
        if (f.size() > 4) { e.owner = f.at(2); e.group = f.at(3); }
    }
    if (e.owner.isEmpty() && (a->flags & SSH_FILEXFER_ATTR_UIDGID)) {
        e.owner = QString::number(a->uid);
        e.group = QString::number(a->gid);
    }
    return e;
}

// ---------------------------------------------------------------- connecting

/// libssh's callback for a key's passphrase: the one typed before, else asked through the prompter and kept
/// in memory (forgotten again when it turns out wrong). 0 = answered, -1 = cancelled or too long.
static int authCallback(const char* prompt, char* buf, size_t len, int echo, int /*verify*/, void* userdata)
{
    auto* d = static_cast<Connection::Impl*>(userdata);
    if (!d->prompter) return -1;
    const QString key = QStringLiteral("passphrase|") + dec(prompt);
    QString answer;
    {
        QMutexLocker l(&g_mutex);
        answer = g_passwords.value(key);
    }
    if (answer.isEmpty()) {
        const auto a = d->prompter->ask(QCoreApplication::translate("Sftp", "SSH key passphrase"),
                                        dec(prompt), !echo);
        if (!a) return -1;
        answer = *a;
        QMutexLocker l(&g_mutex);
        g_passwords.insert(key, answer);   // forgotten again if it turns out wrong
    }
    const QByteArray b = answer.toUtf8();
    if (size_t(b.size()) + 1 > len) return -1;
    memcpy(buf, b.constData(), size_t(b.size()) + 1);
    return 0;
}

/// The server's host key as a SHA256 fingerprint ("SHA256:..."), shown when the key is unknown or changed.
static QString fingerprintOf(ssh_session s)
{
    ssh_key key = nullptr;
    if (ssh_get_server_publickey(s, &key) != SSH_OK) return {};
    unsigned char* hash = nullptr;
    size_t hlen = 0;
    QString out;
    if (ssh_get_publickey_hash(key, SSH_PUBLICKEY_HASH_SHA256, &hash, &hlen) == SSH_OK) {
        char* fp = ssh_get_fingerprint_hash(SSH_PUBLICKEY_HASH_SHA256, hash, hlen);
        out = dec(fp);
        ssh_string_free_char(fp);
        ssh_clean_pubkey_hash(&hash);
    }
    ssh_key_free(key);
    return out;
}

static std::once_flag g_initOnce;
/// Set once a key exchange with ML-KEM failed in this process: the OpenSSL that libssh found at run time
/// cannot make ML-KEM keys (on Windows another program's older libcrypto-3-x64.dll on PATH, e.g. OpenSSL 3.2).
static std::atomic<bool> g_noMlKem{false};
/// The key exchanges that need ML-KEM from OpenSSL; libssh 0.12 offers them first.
static const char kMlKemKex[] = "mlkem768x25519-sha256,mlkem768nistp256-sha256,mlkem1024nistp384-sha384";

/// A new libssh session for loc with all of our options: ssh config, user, port, timeout, known_hosts, the
/// auth callback; without the ML-KEM key exchanges when g_noMlKem is set. Not connected yet; null when
/// out of memory. Used by Connection::connectTo, for the first attempt and for the retry without ML-KEM.
static ssh_session newSession(const Location& loc, ssh_callbacks_struct* callbacks)
{
    ssh_session s = ssh_new();
    if (!s) return nullptr;
    QString knownHosts, sshConfig;
    {
        QMutexLocker l(&g_mutex);
        knownHosts = g_knownHosts;
        sshConfig = g_sshConfig;
    }
    const QByteArray host = loc.host.toUtf8();
    ssh_options_set(s, SSH_OPTIONS_HOST, host.constData());
    // ~/.ssh/config (Host aliases, User, Port, IdentityFile, ...) is read before our own values win.
    if (sshConfig == QLatin1String("-")) {
        bool no = false;
        ssh_options_set(s, SSH_OPTIONS_PROCESS_CONFIG, &no);
    } else if (!sshConfig.isEmpty()) {
        bool no = false;
        ssh_options_set(s, SSH_OPTIONS_PROCESS_CONFIG, &no);
        ssh_options_parse_config(s, sshConfig.toUtf8().constData());
    } else {
        ssh_options_parse_config(s, nullptr);
        bool no = false;   // already done; ssh_connect would read it again
        ssh_options_set(s, SSH_OPTIONS_PROCESS_CONFIG, &no);
    }
    if (!loc.user.isEmpty()) ssh_options_set(s, SSH_OPTIONS_USER, loc.user.toUtf8().constData());
    if (loc.port > 0) { unsigned int p = unsigned(loc.port); ssh_options_set(s, SSH_OPTIONS_PORT, &p); }
    long timeout = 15;
    ssh_options_set(s, SSH_OPTIONS_TIMEOUT, &timeout);
    if (!knownHosts.isEmpty()) ssh_options_set(s, SSH_OPTIONS_KNOWNHOSTS, knownHosts.toUtf8().constData());
    if (g_noMlKem) {
        // "-list": libssh's default key exchanges without these
        const QByteArray without = QByteArray("-") + kMlKemKex;
        ssh_options_set(s, SSH_OPTIONS_KEY_EXCHANGE, without.constData());
    }
    ssh_callbacks_init(callbacks);
    ssh_set_callbacks(s, callbacks);
    return s;
}

/// Connects to loc's server and logs in: ssh config, host key check (an unknown one is confirmed by the
/// person, a changed one refused), then the bookmark's key file, agent and keys, password, keyboard-interactive;
/// then opens the SFTP channel. False and *err when any step fails or is cancelled. Used by shared() and open().
bool Connection::connectTo(const Location& loc, QString* err)
{
    std::call_once(g_initOnce, [] { ssh_init(); });
    d = std::make_unique<Impl>();
    d->loc = loc;
    d->prompter = prompter();
    auto failWith = [&](const QString& m) { d->lastError = m; if (err) *err = m; return false; };

    d->callbacks.userdata = d.get();
    d->callbacks.auth_function = authCallback;
    d->ssh = newSession(loc, &d->callbacks);
    if (!d->ssh) return failWith(QCoreApplication::translate("Sftp", "out of memory"));
    int cr = ssh_connect(d->ssh);
    if (cr != SSH_OK && !g_noMlKem && dec(ssh_get_error(d->ssh)).contains(QLatin1String("ML-KEM"))) {
        // The OpenSSL found at run time cannot do ML-KEM: once more without it (and so from now on).
        g_noMlKem = true;
        Messages::add(QCoreApplication::translate("Sftp", "The OpenSSL library in use cannot do the ML-KEM key exchange "
                                                          "(OpenSSL older than 3.5); other key exchanges are used instead."),
                      Messages::Level::Warning);
        ssh_free(d->ssh);
        d->ssh = newSession(loc, &d->callbacks);
        if (!d->ssh) return failWith(QCoreApplication::translate("Sftp", "out of memory"));
        cr = ssh_connect(d->ssh);
    }
    if (cr != SSH_OK)
        return failWith(QCoreApplication::translate("Sftp", "Cannot connect to %1: %2").arg(loc.display(), dec(ssh_get_error(d->ssh))));

    // ---- is it really that server?
    const QString fp = fingerprintOf(d->ssh);
    switch (ssh_session_is_known_server(d->ssh)) {
    case SSH_KNOWN_HOSTS_OK:
        break;
    case SSH_KNOWN_HOSTS_CHANGED:
    case SSH_KNOWN_HOSTS_OTHER:
        // Could be an attack. Never accept silently; the dialog explains how to fix known_hosts.
        if (d->prompter) d->prompter->confirmHost(loc.display(), fp, true);
        return failWith(QCoreApplication::translate("Sftp", "The host key of %1 has changed. Connection refused; "
                                                            "if the change is expected, remove the old key from known_hosts.").arg(loc.display()));
    case SSH_KNOWN_HOSTS_NOT_FOUND:
    case SSH_KNOWN_HOSTS_UNKNOWN:
        if (!d->prompter || !d->prompter->confirmHost(loc.display(), fp, false))
            return failWith(QCoreApplication::translate("Sftp", "The host key of %1 was not accepted.").arg(loc.display()));
        if (ssh_session_update_known_hosts(d->ssh) != SSH_OK)
            Messages::add(QObject::tr("Could not save the host key: %1").arg(QString::fromUtf8(ssh_get_error(d->ssh))), Messages::Level::Warning);
        break;
    default:
        return failWith(QCoreApplication::translate("Sftp", "Cannot check the host key of %1: %2").arg(loc.display(), dec(ssh_get_error(d->ssh))));
    }

    // ---- log in: a bookmark's key file, agent and keys, then password, then keyboard-interactive
    const std::optional<Credentials> cred = credentialsFor(loc);
    const QString method = cred ? cred->method : QStringLiteral("auto");
    int rc = ssh_userauth_none(d->ssh, nullptr);
    if (rc != SSH_AUTH_SUCCESS) {
        const int methods = ssh_userauth_list(d->ssh, nullptr);
        if ((methods & SSH_AUTH_METHOD_PUBLICKEY) && cred && !cred->keyFile.isEmpty() && method != QLatin1String("password")) {
            ssh_key key = nullptr;
            const QByteArray file = QDir::toNativeSeparators(cred->keyFile).toLocal8Bit();
            const QByteArray stored = cred->passphrase.toUtf8();
            int ir = ssh_pki_import_privkey_file(file.constData(), stored.isEmpty() ? nullptr : stored.constData(),
                                                 nullptr, nullptr, &key);
            for (int attempt = 0; ir != SSH_OK && attempt < 3 && d->prompter && QFile::exists(cred->keyFile); ++attempt) {
                // encrypted and no (or a wrong) passphrase saved
                const auto a = d->prompter->ask(QCoreApplication::translate("Sftp", "SSH key passphrase"),
                    attempt == 0 ? QCoreApplication::translate("Sftp", "Passphrase for %1:").arg(QDir::toNativeSeparators(cred->keyFile))
                                 : QCoreApplication::translate("Sftp", "Wrong passphrase. Passphrase for %1:").arg(QDir::toNativeSeparators(cred->keyFile)),
                    true);
                if (!a) return failWith(QCoreApplication::translate("Sftp", "Login to %1 cancelled").arg(loc.display()));
                ir = ssh_pki_import_privkey_file(file.constData(), a->toUtf8().constData(), nullptr, nullptr, &key);
                if (ir == SSH_OK && cred->passphraseWorked) cred->passphraseWorked(*a);
            }
            if (ir != SSH_OK) {
                if (method == QLatin1String("key"))
                    return failWith(QCoreApplication::translate("Sftp", "Cannot read the key file %1").arg(QDir::toNativeSeparators(cred->keyFile)));
            } else {
                rc = ssh_userauth_publickey(d->ssh, nullptr, key);
                ssh_key_free(key);
                if (rc != SSH_AUTH_SUCCESS && method == QLatin1String("key"))
                    return failWith(QCoreApplication::translate("Sftp", "%1 did not accept the key %2")
                                        .arg(loc.display(), QDir::toNativeSeparators(cred->keyFile)));
            }
        }
        if (rc != SSH_AUTH_SUCCESS && (methods & SSH_AUTH_METHOD_PUBLICKEY) && method == QLatin1String("auto"))
            rc = ssh_userauth_publickey_auto(d->ssh, nullptr, nullptr);
        if (rc != SSH_AUTH_SUCCESS) {   // a wrong passphrase must be asked again next time
            QMutexLocker l(&g_mutex);
            for (auto it = g_passwords.begin(); it != g_passwords.end();)
                it = it.key().startsWith(QLatin1String("passphrase|")) ? g_passwords.erase(it) : std::next(it);
        }
        char* user = nullptr;
        ssh_options_get(d->ssh, SSH_OPTIONS_USER, &user);
        const QString who = dec(user) + '@' + loc.host;
        ssh_string_free_char(user);
        const QString pwKey = loc.key();
        if (cred && !cred->password.isEmpty()) {   // saved with the bookmark: tried first
            QMutexLocker l(&g_mutex);
            if (!g_passwords.contains(pwKey)) g_passwords.insert(pwKey, cred->password);
        }
        bool typedPassword = false;
        for (int attempt = 0; rc != SSH_AUTH_SUCCESS && (methods & SSH_AUTH_METHOD_PASSWORD) && attempt < 3; ++attempt) {
            QString pw;
            { QMutexLocker l(&g_mutex); pw = g_passwords.value(pwKey); }
            if (pw.isEmpty() || attempt > 0) {
                if (!d->prompter) break;
                const auto a = d->prompter->ask(QCoreApplication::translate("Sftp", "Password"),
                                                attempt == 0 ? QCoreApplication::translate("Sftp", "Password for %1:").arg(who)
                                                             : QCoreApplication::translate("Sftp", "Wrong password. Password for %1:").arg(who),
                                                true);
                if (!a) return failWith(QCoreApplication::translate("Sftp", "Login to %1 cancelled").arg(loc.display()));
                pw = *a;
                typedPassword = true;
            }
            rc = ssh_userauth_password(d->ssh, nullptr, pw.toUtf8().constData());
            if (rc == SSH_AUTH_SUCCESS && typedPassword && cred && cred->passwordWorked) cred->passwordWorked(pw);
            QMutexLocker l(&g_mutex);
            if (rc == SSH_AUTH_SUCCESS) g_passwords.insert(pwKey, pw);
            else g_passwords.remove(pwKey);
        }
        if (rc != SSH_AUTH_SUCCESS && (methods & SSH_AUTH_METHOD_INTERACTIVE) && d->prompter) {
            rc = ssh_userauth_kbdint(d->ssh, nullptr, nullptr);
            // servers that ask for the password this way get the saved one once
            QString known = cred ? cred->password : QString();
            while (rc == SSH_AUTH_INFO) {
                const int n = ssh_userauth_kbdint_getnprompts(d->ssh);
                const QString title = dec(ssh_userauth_kbdint_getname(d->ssh));
                for (int i = 0; i < n; ++i) {
                    char echo = 0;
                    const QString prompt = dec(ssh_userauth_kbdint_getprompt(d->ssh, unsigned(i), &echo));
                    if (n == 1 && !echo && !known.isEmpty() && prompt.contains(QLatin1String("assword"))) {
                        ssh_userauth_kbdint_setanswer(d->ssh, unsigned(i), known.toUtf8().constData());
                        known.clear();
                        continue;
                    }
                    const auto a = d->prompter->ask(title.isEmpty() ? who : title, prompt, !echo);
                    if (!a) return failWith(QCoreApplication::translate("Sftp", "Login to %1 cancelled").arg(loc.display()));
                    ssh_userauth_kbdint_setanswer(d->ssh, unsigned(i), a->toUtf8().constData());
                }
                rc = ssh_userauth_kbdint(d->ssh, nullptr, nullptr);
            }
        }
        if (rc != SSH_AUTH_SUCCESS)
            return failWith(QCoreApplication::translate("Sftp", "Login to %1 failed: %2").arg(loc.display(), dec(ssh_get_error(d->ssh))));
    }

    d->sftp = sftp_new(d->ssh);
    if (!d->sftp || sftp_init(d->sftp) != SSH_OK)
        return failWith(QCoreApplication::translate("Sftp", "%1 does not offer SFTP: %2").arg(loc.display(), dec(ssh_get_error(d->ssh))));
    char* h = sftp_canonicalize_path(d->sftp, ".");
    d->homeDir = h ? dec(h) : QStringLiteral("/");
    ssh_string_free_char(h);
    return true;
}

/// Closes the SFTP channel and the SSH session.
Connection::~Connection()
{
    if (!d) return;
    if (d->sftp) sftp_free(d->sftp);
    if (d->ssh) {
        if (ssh_is_connected(d->ssh)) ssh_disconnect(d->ssh);
        ssh_free(d->ssh);
    }
}

static QMutex g_poolMutex;   // also serializes connecting, so a password is asked only once
/// Never destroyed by static destructors: libssh/OpenSSL may be gone by then. Emptied when the
/// application object goes away (connections close politely).
static QHash<QString, std::shared_ptr<Connection>>& pool()
{
    static auto* p = [] {
        auto* h = new QHash<QString, std::shared_ptr<Connection>>;
        qAddPostRoutine([] { QMutexLocker l(&g_poolMutex); pool().clear(); });
        return h;
    }();
    return *p;
}

/// A new private connection (for a job); nullptr and *err when it can't connect.
std::shared_ptr<Connection> Connection::open(const Location& loc, QString* err)
{
    std::shared_ptr<Connection> c(new Connection);
    if (!c->connectTo(loc, err)) return nullptr;
    return c;
}

/// The shared connection to loc's server; connects (and asks for passwords) the first time.
/// nullptr and *err when it can't connect. Example: auto c = Connection::shared(Location::parse(url), &err)
std::shared_ptr<Connection> Connection::shared(const Location& loc, QString* err)
{
    QMutexLocker l(&g_poolMutex);
    auto it = pool().find(loc.key());
    if (it != pool().end()) {
        if ((*it)->isAlive()) return *it;
        pool().erase(it);
    }
    auto c = open(loc, err);
    if (c) pool().insert(loc.key(), c);
    return c;
}

/// The shared connection if one is open already, else nullptr. Never connects or asks, and does not wait while
/// another connection is being made (that may be waiting for a password): nullptr then. For the GUI thread:
/// path completion, and the "connected" condition of the right-click menus (Disconnect).
std::shared_ptr<Connection> Connection::existing(const Location& loc)
{
    if (!g_poolMutex.tryLock()) return nullptr;
    auto it = pool().find(loc.key());
    std::shared_ptr<Connection> c = it != pool().end() ? *it : nullptr;
    g_poolMutex.unlock();
    return c && c->isAlive() ? c : nullptr;
}

/// Forgets the shared connection to loc's server (after a broken connection): the next shared() reconnects.
void Connection::dropShared(const Location& loc)
{
    QMutexLocker l(&g_poolMutex);
    pool().remove(loc.key());
}

/// Closes the shared connections to every server not in keys (Location::key()): no file display shows a folder
/// there any more (FilePane, after a tab or window closed or a display went elsewhere). Passwords typed in stay
/// remembered, so going back connects without asking. False, and nothing closed, while another connection is
/// being made (it may be waiting for a password): the caller tries again later. Never waits.
bool Connection::dropSharedExcept(const QSet<QString>& keys)
{
    QList<std::shared_ptr<Connection>> closing;   // closed after the lock is released (that talks to the server)
    if (!g_poolMutex.tryLock()) return false;
    for (auto it = pool().begin(); it != pool().end();) {
        if (keys.contains(it.key())) { ++it; continue; }
        closing << it.value();
        it = pool().erase(it);
    }
    g_poolMutex.unlock();
    return true;
}

/// whether the session and its SFTP channel are still connected
bool Connection::isAlive()
{
    QMutexLocker l(&d->mutex);
    return d->ssh && ssh_is_connected(d->ssh) && d->sftp;
}

/// the last error text of this connection
QString Connection::lastError() const { return d->lastError; }
/// The login folder on the server (absolute), as found when connecting.
QString Connection::home() { return d->homeDir; }

// ---------------------------------------------------------------- operations

#define LOCK QMutexLocker locker(&d->mutex)

/// The items of folder path (without . and ..); cancelled() returning true stops early (false).
/// Example: QList<Entry> e; c->list("/srv", &e, &err)
bool Connection::list(const QString& path, QList<Entry>* out, QString* err, const std::function<bool()>& cancelled)
{
    LOCK;
    sftp_dir dir = sftp_opendir(d->sftp, enc(path).constData());
    if (!dir) { const QString e = sftpError(path); if (err) *err = e; return false; }
    QList<Entry> entries;
    QList<int> links;
    while (sftp_attributes a = sftp_readdir(d->sftp, dir)) {
        const QString name = dec(a->name);
        if (name != QLatin1String(".") && name != QLatin1String("..")) {
            if (a->type == SSH_FILEXFER_TYPE_SYMLINK) links << int(entries.size());
            entries << toEntry(a, name);
        }
        sftp_attributes_free(a);
        if (cancelled && cancelled()) { sftp_closedir(dir); if (err) *err = QStringLiteral("cancelled"); return false; }
    }
    const bool complete = sftp_dir_eof(dir);
    sftp_closedir(dir);
    if (!complete) { const QString e = sftpError(path); if (err) *err = e; return false; }
    // Links: show what they point to (a link to a folder behaves like a folder).
    const QString base = path.endsWith('/') ? path : path + '/';
    for (int i : std::as_const(links)) {
        if (sftp_attributes a = sftp_stat(d->sftp, enc(base + entries.at(i).name).constData())) {
            Entry t = toEntry(a, entries.at(i).name);
            t.isLink = true;
            t.owner = entries.at(i).owner;
            t.group = entries.at(i).group;
            entries[i] = t;
            sftp_attributes_free(a);
        }
    }
    *out = entries;
    return true;
}

/// One item, following links; nullopt (and *err) when it is not there or can't be read. Example: if (c->stat("/srv/x")) ...
std::optional<Entry> Connection::stat(const QString& path, QString* err)
{
    LOCK;
    sftp_attributes a = sftp_stat(d->sftp, enc(path).constData());
    if (!a) { const QString e = sftpError(path); if (err) *err = e; return std::nullopt; }
    Entry e = toEntry(a, path.mid(path.lastIndexOf('/') + 1));
    sftp_attributes_free(a);
    return e;
}

/// One item, the link itself when it is a link; nullopt (and *err) when it is not there.
std::optional<Entry> Connection::lstat(const QString& path, QString* err)
{
    LOCK;
    sftp_attributes a = sftp_lstat(d->sftp, enc(path).constData());
    if (!a) { const QString e = sftpError(path); if (err) *err = e; return std::nullopt; }
    Entry e = toEntry(a, path.mid(path.lastIndexOf('/') + 1));
    sftp_attributes_free(a);
    return e;
}

#define SIMPLE(call, path) \
    LOCK; \
    if ((call) == 0) return true; \
    const QString e = sftpError(path); \
    if (err) *err = e; \
    return false

/// Creates one folder with mode (not its parents). Example: c->mkdir("/srv/new", &err)
bool Connection::mkdir(const QString& path, QString* err, uint mode) { SIMPLE(sftp_mkdir(d->sftp, enc(path).constData(), mode_t(mode)), path); }
/// Renames or moves from to on this server (to must not exist). Example: c->rename("/srv/a", "/srv/b", &err)
bool Connection::rename(const QString& from, const QString& to, QString* err) { SIMPLE(sftp_rename(d->sftp, enc(from).constData(), enc(to).constData()), from); }
/// Deletes one file (or link).
bool Connection::removeFile(const QString& path, QString* err) { SIMPLE(sftp_unlink(d->sftp, enc(path).constData()), path); }
/// Deletes one empty folder.
bool Connection::removeDir(const QString& path, QString* err) { SIMPLE(sftp_rmdir(d->sftp, enc(path).constData()), path); }
/// Sets the POSIX mode bits of path. Example: c->setPerms("/srv/run.sh", 0755, &err)
bool Connection::setPerms(const QString& path, uint mode, QString* err) { SIMPLE(sftp_chmod(d->sftp, enc(path).constData(), mode_t(mode)), path); }
/// Creates the link linkPath pointing to target.
bool Connection::symlink(const QString& target, const QString& linkPath, QString* err) { SIMPLE(sftp_symlink(d->sftp, enc(target).constData(), enc(linkPath).constData()), linkPath); }

/// Sets the modification (and access) time of path, e.g. after a copy so it keeps the original's date.
bool Connection::setTimes(const QString& path, const QDateTime& modified, QString* err)
{
    struct timeval tv[2];
    tv[0].tv_sec = tv[1].tv_sec = long(modified.toSecsSinceEpoch());
    tv[0].tv_usec = tv[1].tv_usec = 0;
    SIMPLE(sftp_utimes(d->sftp, enc(path).constData(), tv), path);
}

/// Where the link path points ("" and *err on failure).
QString Connection::readLink(const QString& path, QString* err)
{
    LOCK;
    char* t = sftp_readlink(d->sftp, enc(path).constData());
    if (!t) { const QString e = sftpError(path); if (err) *err = e; return {}; }
    const QString out = dec(t);
    ssh_string_free_char(t);
    return out;
}

/// Free and total bytes of the disk holding path; false when the server can't tell (no statvfs extension).
/// Copies the file path on the server into localFile (replaced if it is there), at most maxBytes of it
/// (-1: all): its start, or with fromEnd its last maxBytes. False and *err when it cannot be read or written.
/// Runs on a worker thread. Used to open a server's file in its program (FilePane::openRemoteFile) and by the
/// preview (only the start or the end of a long text).
/// Example: c->download("/srv/app.log", "C:/Temp/app.log", 64 * 1024, &err, true)
bool Connection::download(const QString& path, const QString& localFile, qint64 maxBytes, QString* err, bool fromEnd)
{
    auto in = openFile(path, false, err);
    if (!in) return false;
    if (fromEnd && maxBytes > 0) {
        const std::optional<Entry> e = stat(path, err);
        if (!e) return false;
        if (e->size > maxBytes && !in->seek(e->size - maxBytes)) { if (err) *err = lastError(); return false; }
    }
    QFile out(localFile);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) { if (err) *err = out.errorString(); return false; }
    QByteArray buf(64 * 1024, Qt::Uninitialized);
    for (qint64 left = maxBytes; left != 0;) {   // -1: until the end
        const qint64 n = in->read(buf.data(), left < 0 ? buf.size() : qMin<qint64>(buf.size(), left));
        if (n < 0) { if (err) *err = lastError(); return false; }
        if (n == 0) break;
        if (out.write(buf.constData(), n) != n) { if (err) *err = out.errorString(); return false; }
        if (left > 0) left -= n;
    }
    return true;
}

bool Connection::freeSpace(const QString& path, qint64* freeBytes, qint64* totalBytes)
{
    LOCK;
    if (!sftp_extension_supported(d->sftp, "statvfs@openssh.com", "2")) return false;
    sftp_statvfs_t v = sftp_statvfs(d->sftp, enc(path).constData());
    if (!v) return false;
    if (freeBytes) *freeBytes = qint64(v->f_bavail * v->f_frsize);
    if (totalBytes) *totalBytes = qint64(v->f_blocks * v->f_frsize);
    sftp_statvfs_free(v);
    return true;
}

class SftpFile : public File
{
public:
    SftpFile(Connection* c, sftp_file f, const QString& path) : m_c(c), m_f(f), m_path(path) {}
    ~SftpFile() override { close(); }
    qint64 read(char* buf, qint64 max) override
    {
        QMutexLocker l(&m_c->d->mutex);
        const ssize_t n = sftp_read(m_f, buf, size_t(max));
        if (n < 0) m_c->sftpError(m_path);
        return qint64(n);
    }
    bool seek(qint64 pos) override
    {
        QMutexLocker l(&m_c->d->mutex);
        if (sftp_seek64(m_f, uint64_t(pos)) == 0) return true;
        m_c->sftpError(m_path);
        return false;
    }
    qint64 write(const char* buf, qint64 n) override
    {
        QMutexLocker l(&m_c->d->mutex);
        qint64 done = 0;
        while (done < n) {   // the server takes at most ~256 KB per request
            const ssize_t w = sftp_write(m_f, buf + done, size_t(qMin<qint64>(n - done, 64 * 1024)));
            if (w <= 0) { m_c->sftpError(m_path); return -1; }
            done += w;
        }
        return done;
    }
    bool close() override
    {
        if (!m_f) return true;
        QMutexLocker l(&m_c->d->mutex);
        const bool ok = sftp_close(m_f) == SSH_NO_ERROR;
        m_f = nullptr;
        return ok;
    }

private:
    Connection* m_c;
    sftp_file m_f;
    QString m_path;
};

/// Opens a file to read, or to write (created or emptied, with mode); nullptr and *err when it can't.
std::unique_ptr<File> Connection::openFile(const QString& path, bool write, QString* err, uint mode)
{
    LOCK;
    const int flags = write ? (O_WRONLY | O_CREAT | O_TRUNC) : O_RDONLY;
    sftp_file f = sftp_open(d->sftp, enc(path).constData(), flags, mode_t(mode));
    if (!f) { const QString e = sftpError(path); if (err) *err = e; return nullptr; }
    return std::make_unique<SftpFile>(this, f, path);
}

} // namespace Remote

#else // ======================================================== built without libssh

namespace Remote {

struct Connection::Impl {};

/// Built without libssh: no SFTP. Every Connection function below fails with that message (noSupport).
bool available() { return false; }
static QString noSupport() { return QCoreApplication::translate("Sftp", "Directory Maestro was built without SFTP support (libssh)."); }

Connection::~Connection() = default;
bool Connection::connectTo(const Location&, QString* err) { if (err) *err = noSupport(); return false; }
std::shared_ptr<Connection> Connection::open(const Location&, QString* err) { if (err) *err = noSupport(); return nullptr; }
std::shared_ptr<Connection> Connection::shared(const Location&, QString* err) { if (err) *err = noSupport(); return nullptr; }
void Connection::dropShared(const Location&) {}
bool Connection::dropSharedExcept(const QSet<QString>&) { return true; }
std::shared_ptr<Connection> Connection::existing(const Location&) { return nullptr; }
QString Connection::home() { return {}; }
bool Connection::list(const QString&, QList<Entry>*, QString* err, const std::function<bool()>&) { if (err) *err = noSupport(); return false; }
std::optional<Entry> Connection::stat(const QString&, QString*) { return std::nullopt; }
std::optional<Entry> Connection::lstat(const QString&, QString*) { return std::nullopt; }
bool Connection::mkdir(const QString&, QString*, uint) { return false; }
bool Connection::rename(const QString&, const QString&, QString*) { return false; }
bool Connection::removeFile(const QString&, QString*) { return false; }
bool Connection::removeDir(const QString&, QString*) { return false; }
bool Connection::setTimes(const QString&, const QDateTime&, QString*) { return false; }
bool Connection::setPerms(const QString&, uint, QString*) { return false; }
QString Connection::readLink(const QString&, QString*) { return {}; }
bool Connection::symlink(const QString&, const QString&, QString*) { return false; }
std::unique_ptr<File> Connection::openFile(const QString&, bool, QString*, uint) { return nullptr; }
bool Connection::freeSpace(const QString&, qint64*, qint64*) { return false; }
bool Connection::download(const QString&, const QString&, qint64, QString* err, bool) { if (err) *err = noSupport(); return false; }
bool Connection::isAlive() { return false; }
QString Connection::lastError() const { return noSupport(); }
QString Connection::sftpError(const QString&) { return noSupport(); }

} // namespace Remote

#endif
