// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "SftpUi.h"
#include "UtilsJson.h"
#include "CommandRegistry.h"
#include "FilePane.h"
#include "Window.h"
#include "FolderTab.h"
#include "Sftp.h"
#include "ToolbarBuilder.h"
#include "Secrets.h"
#include "Icons.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QFileDialog>
#include <QHash>
#include <QMenu>
#include <QMutex>
#include <QToolButton>
#include <QUuid>
#include <QPointer>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QThread>
#include <QVBoxLayout>

namespace {

// Runs fn on the GUI thread and waits for it (the caller is a worker that is connecting).
template <typename Fn>
auto onGuiThread(Fn fn) -> decltype(fn())
{
    if (QThread::currentThread() == qApp->thread()) return fn();
    decltype(fn()) result{};
    QMetaObject::invokeMethod(qApp, [&] { result = fn(); }, Qt::BlockingQueuedConnection);
    return result;
}

class DialogPrompter : public Remote::Prompter
{
public:
    std::optional<QString> ask(const QString& title, const QString& prompt, bool secret) override
    {
        return onGuiThread([&]() -> std::optional<QString> {
            bool ok = false;
            const QString text = QInputDialog::getText(QApplication::activeWindow(), title, prompt,
                                                       secret ? QLineEdit::Password : QLineEdit::Normal, QString(), &ok);
            if (!ok) return std::nullopt;
            return text;
        });
    }
    bool confirmHost(const QString& host, const QString& fingerprint, bool changed) override
    {
        return onGuiThread([&] {
            QMessageBox box(QApplication::activeWindow());
            if (changed) {
                box.setIcon(QMessageBox::Critical);
                box.setWindowTitle(QObject::tr("Host key changed"));
                box.setText(QObject::tr("<b>The host key of %1 has changed.</b>").arg(host.toHtmlEscaped()));
                box.setInformativeText(QObject::tr("Someone could be intercepting the connection, or the server was reinstalled.\n\n"
                                                   "New fingerprint:\n%1\n\nDirectory Maestro does not connect. If the change is expected, "
                                                   "remove the old key with:\nssh-keygen -R %2").arg(fingerprint, host));
                box.setStandardButtons(QMessageBox::Ok);
                box.exec();
                return false;
            }
            box.setIcon(QMessageBox::Question);
            box.setWindowTitle(QObject::tr("Unknown server"));
            box.setText(QObject::tr("The authenticity of <b>%1</b> cannot be checked yet.").arg(host.toHtmlEscaped()));
            box.setInformativeText(QObject::tr("Key fingerprint:\n%1\n\nCompare it with the one the server's administrator "
                                               "gave you. Trust this server and remember its key?").arg(fingerprint));
            auto* yes = box.addButton(QObject::tr("Trust and Connect"), QMessageBox::AcceptRole);
            box.addButton(QMessageBox::Cancel);
            box.exec();
            return box.clickedButton() == yes;
        });
    }
};

QString bookmarksFile() { return ToolbarBuilder::configDir() + QStringLiteral("/servers.json"); }

QMutex g_sessionMutex;
QHash<QString, QString> g_session;   // "id|what" -> typed secret (memory only)
std::function<void(QMenu*)> g_menuHook;

QString sessionSecret(const QString& id, const QString& what)
{
    QMutexLocker l(&g_sessionMutex);
    return g_session.value(id + '|' + what);
}

// The login details of a bookmarked server; runs on the connecting worker thread.
std::optional<Remote::Credentials> credentialsFor(const Remote::Location& loc)
{
    const std::optional<RemoteUi::Bookmark> b = RemoteUi::bookmarkFor(loc.url());
    if (!b) return std::nullopt;
    Remote::Credentials c;
    c.method = b->auth;
    c.keyFile = b->keyFile;
    c.password = sessionSecret(b->id, "password");
    if (c.password.isEmpty() && b->savePassword) c.password = Secrets::load(RemoteUi::secretKey(*b, "password")).value_or(QString());
    c.passphrase = sessionSecret(b->id, "passphrase");
    if (c.passphrase.isEmpty() && b->savePassphrase) c.passphrase = Secrets::load(RemoteUi::secretKey(*b, "passphrase")).value_or(QString());
    const RemoteUi::Bookmark bm = *b;
    // typed in at the question and it worked: saved, if the bookmark says so (a wrong saved one is replaced)
    c.passwordWorked = [bm](const QString& pw) {
        if (bm.savePassword) Secrets::store(RemoteUi::secretKey(bm, "password"), pw);
        else RemoteUi::setSessionSecret(bm.id, "password", pw);
    };
    c.passphraseWorked = [bm](const QString& pp) {
        if (bm.savePassphrase) Secrets::store(RemoteUi::secretKey(bm, "passphrase"), pp);
        else RemoteUi::setSessionSecret(bm.id, "passphrase", pp);
    };
    return c;
}

/// Opens url (`sftp://user@host/path`) in pane, else in the window's source pane (the side with the colour).
/// NavConnect passes the pane it started with, so a dialog in between can't change the side.
void connectTo(Window* l, const QString& url, FilePane* pane = nullptr)
{
    FilePane* p = pane ? pane : l ? l->source() : nullptr;
    if (!p) return;
    if (!Remote::available()) {
        QMessageBox::information(l, QObject::tr("Connect to Server"),
            QObject::tr("Directory Maestro was built without SFTP support. Install libssh "
                        "(Linux: libssh-dev, Windows: vcpkg install libssh) and build again."));
        return;
    }
    p->goTo(url);
}

} // namespace

namespace RemoteUi {

void install()
{
    Remote::setDefaultPrompterFactory([] { return std::make_shared<DialogPrompter>(); });
    Remote::setCredentialProvider(credentialsFor);
}

QString secretKey(const Bookmark& b, const QString& what) { return QStringLiteral("sftp/%1/%2").arg(b.id, what); }

void setSessionSecret(const QString& id, const QString& what, const QString& secret)
{
    QMutexLocker l(&g_sessionMutex);
    if (secret.isEmpty()) g_session.remove(id + '|' + what);
    else g_session.insert(id + '|' + what, secret);
}

QList<Bookmark> bookmarks()
{
    QList<Bookmark> out;
    const QJsonArray a = UtilsJson::read(bookmarksFile()).value("servers").toArray();
    for (const QJsonValue& v : a) {
        const QJsonObject o = v.toObject();
        if (!Remote::isRemote(o.value("url").toString())) continue;
        Bookmark b;
        b.name = o.value("name").toString();
        b.url = o.value("url").toString();
        b.id = o.value("id").toString();
        if (b.id.isEmpty()) b.id = b.url;   // older files: no id yet (saving gives one)
        const QString auth = o.value("auth").toString();
        if (auth == "password" || auth == "key") b.auth = auth;
        b.keyFile = o.value("keyFile").toString();
        b.savePassword = o.value("savePassword").toBool();
        b.savePassphrase = o.value("savePassphrase").toBool();
        out.append(b);
    }
    return out;
}

bool saveBookmarks(const QList<Bookmark>& list)
{
    QJsonArray a;
    for (Bookmark b : list) {
        if (b.id.isEmpty() || Remote::isRemote(b.id)) b.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QJsonObject o{{"name", b.name}, {"url", b.url}, {"id", b.id}};
        if (b.auth != "auto") o["auth"] = b.auth;
        if (!b.keyFile.isEmpty()) o["keyFile"] = b.keyFile;
        if (b.savePassword) o["savePassword"] = true;
        if (b.savePassphrase) o["savePassphrase"] = true;
        a.append(o);
    }
    return UtilsJson::write(bookmarksFile(), QJsonObject{{"servers", a}});
}

std::optional<Bookmark> bookmarkFor(const QString& url)
{
    const QString key = Remote::Location::parse(url).key();
    for (const Bookmark& b : bookmarks())
        if (Remote::Location::parse(b.url).key() == key) return b;
    return std::nullopt;
}

void setMenuTestHook(std::function<void(QMenu*)> hook) { g_menuHook = std::move(hook); }

QMenu* bookmarkMenu(Window* l, QWidget* parent)
{
    auto* m = new QMenu(parent);
    m->setObjectName("serverBookmarkMenu");
    addBookmarkEntries(m, l);
    m->addSeparator();
    QAction* edit = m->addAction(Icons::get("network-server"), QObject::tr("Edit SFTP Bookmarks..."));
    edit->setObjectName("editServerBookmarks");
    QObject::connect(edit, &QAction::triggered, l, [l] { l->runCommand(Cmd::NavConnect, {}); });
    return m;
}

QList<QAction*> bookmarkActions(Window* l, QObject* parent)
{
    QList<QAction*> out;
    const QList<Bookmark> list = bookmarks();
    if (list.isEmpty()) {
        auto* none = new QAction(QObject::tr("(no SFTP bookmarks yet)"), parent);
        none->setEnabled(false);
        none->setObjectName("noServerBookmarks");
        out << none;
    }
    QPointer<Window> lp(l);
    for (const Bookmark& b : list) {
        auto* a = new QAction(Icons::get("network-server"), b.name.isEmpty() ? b.url : b.name, parent);
        a->setToolTip(b.url);
        a->setObjectName("serverBookmark");
        a->setData(b.url);
        const QString url = b.url;
        QObject::connect(a, &QAction::triggered, a, [lp, url] { if (lp) connectTo(lp, url); });
        out << a;
    }
    return out;
}

void addBookmarkEntries(QMenu* m, Window* l) { m->addActions(bookmarkActions(l, m)); }

} // namespace RemoteUi

// ------------------------------------------------------------------ command handlers (see CommandList.h)

// without arguments: the bookmark dialog; {"url": ...} or {"bookmark": name} connect straight away
void CmdRun::NavConnect(Window* l, Args args)
{
    using namespace RemoteUi;
    QPointer<FilePane> p = l->source();   // the side with the colour when the command started
    if (!p) return;
    QString url = args.value("url").toString();
    const QString name = args.value("bookmark").toString();
    if (url.isEmpty() && !name.isEmpty()) {
        for (const Bookmark& b : bookmarks())
            if (b.name.compare(name, Qt::CaseInsensitive) == 0) url = b.url;
        if (url.isEmpty()) { l->showMessage(QObject::tr("No SFTP bookmark called \"%1\"").arg(name)); return; }
    }
    if (url.isEmpty()) {
        ConnectDialog dlg(l);
        if (p->isServer()) dlg.setUrl(p->path());
        if (dlg.exec() != QDialog::Accepted || !p) return;
        url = dlg.url();
    }
    connectTo(l, url, p);
}

// the bookmarks as a menu (below the toolbar button that was pressed, else at the mouse)
void CmdRun::NavServerBookmarks(Window* l, Args)
{
    using namespace RemoteUi;
    QMenu* m = bookmarkMenu(l, l);
    m->setAttribute(Qt::WA_DeleteOnClose);
    if (g_menuHook) { g_menuHook(m); m->deleteLater(); return; }
    QPoint at = QCursor::pos();
    if (auto* b = qobject_cast<QToolButton*>(QApplication::widgetAt(at))) at = b->mapToGlobal(b->rect().bottomLeft());
    m->popup(at);
}

// {"path": url} (else the active pane's folder): closes the open connection to that server and forgets the
// password typed in for it. Panes showing the server keep their list and say so; Reconnect (or going to
// another folder there) connects again. Copy and move jobs have connections of their own and go on.
void CmdRun::NavDisconnect(Window* l, Args args)
{
    QString url = args.value("path").toString();
    if (url.isEmpty() && l->source()) url = l->source()->path();
    if (!Remote::isRemote(url)) return;
    const Remote::Location loc = Remote::Location::parse(url);
    if (!loc.isValid()) return;
    Remote::Connection::dropShared(loc);
    Remote::forgetPassword(loc);
    for (Window* w : Window::all())
        for (FolderTab* t : w->allTabs())
            if (FilePane* p = t->pane(); p && p->isServer() && Remote::sameServer(p->path(), url))
                p->showDisconnected(loc.display());
}

// ------------------------------------------------------------------ dialog

ConnectDialog::ConnectDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("SFTP Bookmarks"));
    auto* lay = new QHBoxLayout(this);

    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("Bookmarks:"), this));
    m_list = new QListWidget(this);
    m_list->setObjectName("serverList");
    m_list->setMinimumWidth(180);
    left->addWidget(m_list, 1);
    auto* listButtons = new QHBoxLayout;
    auto* add = new QPushButton(tr("New"), this);
    add->setObjectName("serverNew");
    auto* del = new QPushButton(tr("Delete"), this);
    del->setObjectName("serverDelete");
    listButtons->addWidget(add);
    listButtons->addWidget(del);
    left->addLayout(listButtons);
    lay->addLayout(left);

    auto* right = new QVBoxLayout;
    auto* form = new QFormLayout;
    m_name = new QLineEdit(this);
    m_name->setObjectName("serverName");
    m_name->setPlaceholderText(tr("shown in the bookmark menu"));
    m_host = new QLineEdit(this);
    m_host->setObjectName("serverHost");
    m_host->setPlaceholderText(tr("name or address, or a Host from ~/.ssh/config"));
    m_port = new QSpinBox(this);
    m_port->setObjectName("serverPort");
    m_port->setRange(0, 65535);
    m_port->setSpecialValueText(tr("default (22)"));
    m_user = new QLineEdit(this);
    m_user->setObjectName("serverUser");
    m_user->setPlaceholderText(tr("default"));
    m_folder = new QLineEdit(this);
    m_folder->setObjectName("serverFolder");
    m_folder->setPlaceholderText(tr("home folder"));
    form->addRow(tr("Bookmark name:"), m_name);
    form->addRow(tr("Server:"), m_host);
    form->addRow(tr("Port:"), m_port);
    form->addRow(tr("User:"), m_user);
    form->addRow(tr("Start folder:"), m_folder);

    m_auth = new QComboBox(this);
    m_auth->setObjectName("serverAuth");
    m_auth->addItem(tr("Automatic: SSH agent and keys, then password"), "auto");
    m_auth->addItem(tr("Password"), "password");
    m_auth->addItem(tr("Private key file"), "key");
    form->addRow(tr("Login:"), m_auth);
    m_password = new QLineEdit(this);
    m_password->setObjectName("serverPassword");
    m_password->setEchoMode(QLineEdit::Password);
    m_savePassword = new QCheckBox(tr("Save"), this);
    m_savePassword->setObjectName("serverSavePassword");
    auto* pwRow = new QHBoxLayout;
    pwRow->addWidget(m_password, 1);
    pwRow->addWidget(m_savePassword);
    form->addRow(tr("Password:"), pwRow);

    m_keyRow = new QWidget(this);
    auto* keyLay = new QHBoxLayout(m_keyRow);
    keyLay->setContentsMargins(0, 0, 0, 0);
    m_keyFile = new QLineEdit(m_keyRow);
    m_keyFile->setObjectName("serverKeyFile");
    m_keyFile->setPlaceholderText(tr("e.g. ~/.ssh/id_ed25519"));
    auto* browse = new QPushButton(tr("Browse..."), m_keyRow);
    browse->setObjectName("serverKeyBrowse");
    keyLay->addWidget(m_keyFile, 1);
    keyLay->addWidget(browse);
    form->addRow(tr("Key file:"), m_keyRow);
    m_passphrase = new QLineEdit(this);
    m_passphrase->setObjectName("serverPassphrase");
    m_passphrase->setEchoMode(QLineEdit::Password);
    m_savePassphrase = new QCheckBox(tr("Save"), this);
    m_savePassphrase->setObjectName("serverSavePassphrase");
    auto* ppRow = new QHBoxLayout;
    ppRow->addWidget(m_passphrase, 1);
    ppRow->addWidget(m_savePassphrase);
    form->addRow(tr("Key passphrase:"), ppRow);
    right->addLayout(form);

    m_storeNote = new QLabel(this);
    m_storeNote->setObjectName("serverStoreNote");
    m_storeNote->setWordWrap(true);
    if (Secrets::available())
        m_storeNote->setText(tr("Saved passwords and passphrases go to %1, not into Directory Maestro's settings. "
                                "Empty fields are asked for when connecting; what you type there is kept in "
                                "memory until Directory Maestro quits.").arg(Secrets::storeName()));
    else
        m_storeNote->setText(tr("No credential store was found on this system (Linux: install libsecret and a "
                                "keyring such as GNOME Keyring or KWallet), so passwords cannot be saved. "
                                "They are asked for when connecting and kept in memory until Directory Maestro quits."));
    right->addWidget(m_storeNote);
    m_savePassword->setEnabled(Secrets::available());
    m_savePassphrase->setEnabled(Secrets::available());
    right->addStretch(1);
    auto* buttons = new QDialogButtonBox(this);
    auto* connectBtn = buttons->addButton(tr("Connect"), QDialogButtonBox::AcceptRole);
    connectBtn->setObjectName("serverConnect");
    connectBtn->setDefault(true);
    auto* save = buttons->addButton(tr("Save Bookmark"), QDialogButtonBox::ActionRole);
    save->setObjectName("serverSave");
    buttons->addButton(QDialogButtonBox::Close);
    right->addWidget(buttons);
    lay->addLayout(right, 1);

    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        if (m_host->text().trimmed().isEmpty()) { m_host->setFocus(); return; }
        // typed but not saved: used for this connection (and until Directory Maestro quits)
        const RemoteUi::Bookmark b = bookmark();
        if (!m_id.isEmpty()) applySecrets(b);
        else if (!m_password->text().isEmpty())   // no bookmark: tried first, like a typed answer
            Remote::rememberPassword(Remote::Location::parse(b.url), m_password->text());
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(save, &QPushButton::clicked, this, &ConnectDialog::saveBookmark);
    connect(del, &QPushButton::clicked, this, &ConnectDialog::deleteBookmark);
    connect(add, &QPushButton::clicked, this, &ConnectDialog::newBookmark);
    connect(m_auth, &QComboBox::currentIndexChanged, this, &ConnectDialog::updateAuthFields);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString start = m_keyFile->text().isEmpty() ? QDir::homePath() + QStringLiteral("/.ssh")
                                                          : QFileInfo(m_keyFile->text()).absolutePath();
        const QString f = QFileDialog::getOpenFileName(this, tr("Private key file"), start);
        if (!f.isEmpty()) m_keyFile->setText(QDir::toNativeSeparators(f));
    });
    connect(m_list, &QListWidget::currentRowChanged, this, &ConnectDialog::showBookmark);
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this] { accept(); });
    fillList();
    updateAuthFields();
    m_host->setFocus();
}

void ConnectDialog::updateAuthFields()
{
    const QString a = m_auth->currentData().toString();
    m_keyRow->setEnabled(a != "password");
    m_passphrase->setEnabled(a != "password");
    m_savePassphrase->setEnabled(a != "password" && Secrets::available());
    m_password->setEnabled(a != "key");
    m_savePassword->setEnabled(a != "key" && Secrets::available());
}

void ConnectDialog::fillList()
{
    m_list->clear();
    for (const RemoteUi::Bookmark& b : RemoteUi::bookmarks()) {
        auto* it = new QListWidgetItem(b.name.isEmpty() ? b.url : b.name, m_list);
        it->setData(Qt::UserRole, b.id);
        it->setToolTip(b.url);
    }
}

bool ConnectDialog::selectBookmark(const QString& name)
{
    const auto found = m_list->findItems(name, Qt::MatchExactly);
    if (found.isEmpty()) return false;
    m_list->setCurrentItem(found.first());
    return true;
}

void ConnectDialog::showBookmark(int row)
{
    if (row < 0) return;
    const QString id = m_list->item(row)->data(Qt::UserRole).toString();
    for (const RemoteUi::Bookmark& b : RemoteUi::bookmarks()) {
        if (b.id != id) continue;
        m_id = b.id;
        setUrl(b.url);
        m_name->setText(m_list->item(row)->text());
        m_auth->setCurrentIndex(qMax(0, m_auth->findData(b.auth)));
        m_keyFile->setText(QDir::toNativeSeparators(b.keyFile));
        // saved secrets are not shown; an empty field keeps them
        m_password->clear();
        m_passphrase->clear();
        m_savePassword->setChecked(b.savePassword);
        m_savePassphrase->setChecked(b.savePassphrase);
        m_password->setPlaceholderText(b.savePassword ? tr("saved (type to replace)") : tr("asked when needed"));
        m_passphrase->setPlaceholderText(b.savePassphrase ? tr("saved (type to replace)") : tr("asked when needed"));
        updateAuthFields();
        return;
    }
}

void ConnectDialog::newBookmark()
{
    m_list->setCurrentRow(-1);
    m_list->clearSelection();
    m_id.clear();
    for (QLineEdit* e : {m_name, m_host, m_user, m_folder, m_password, m_keyFile, m_passphrase}) e->clear();
    m_password->setPlaceholderText(tr("asked when needed"));
    m_passphrase->setPlaceholderText(tr("asked when needed"));
    m_port->setValue(0);
    m_auth->setCurrentIndex(0);
    m_savePassword->setChecked(false);
    m_savePassphrase->setChecked(false);
    m_host->setFocus();
}

QString ConnectDialog::url() const
{
    Remote::Location l;
    l.host = m_host->text().trimmed();
    l.user = m_user->text().trimmed();
    l.port = m_port->value();
    QString f = m_folder->text().trimmed();
    if (!f.isEmpty() && !f.startsWith('/') && !f.startsWith('~')) f.prepend('/');
    l.path = f == QLatin1String("~") ? QString() : f;
    return l.url();
}

void ConnectDialog::setUrl(const QString& url)
{
    const Remote::Location l = Remote::Location::parse(url);
    m_host->setText(l.host);
    m_user->setText(l.user);
    m_port->setValue(l.port);
    m_folder->setText(l.path);
}

RemoteUi::Bookmark ConnectDialog::bookmark() const
{
    RemoteUi::Bookmark b;
    b.id = m_id;
    b.url = url();
    b.name = m_name->text().trimmed();
    if (b.name.isEmpty()) b.name = Remote::Location::parse(b.url).display();
    b.auth = m_auth->currentData().toString();
    b.keyFile = QDir::fromNativeSeparators(m_keyFile->text().trimmed());
    b.savePassword = m_savePassword->isChecked() && Secrets::available();
    b.savePassphrase = m_savePassphrase->isChecked() && Secrets::available();
    return b;
}

void ConnectDialog::applySecrets(const RemoteUi::Bookmark& b)
{
    struct F { QLineEdit* edit; bool save; const char* what; };
    for (const F& f : {F{m_password, b.savePassword, "password"}, F{m_passphrase, b.savePassphrase, "passphrase"}}) {
        const QString key = RemoteUi::secretKey(b, QLatin1String(f.what));
        const QString typed = f.edit->text();
        if (!f.save) {
            Secrets::remove(key);
            RemoteUi::setSessionSecret(b.id, QLatin1String(f.what), typed);   // this run only
        } else if (!typed.isEmpty()) {
            QString err;
            if (!Secrets::store(key, typed, &err))
                QMessageBox::warning(this, windowTitle(), tr("The %1 could not be saved in %2: %3")
                                                              .arg(f.edit == m_password ? tr("password") : tr("passphrase"),
                                                                   Secrets::storeName(), err));
            RemoteUi::setSessionSecret(b.id, QLatin1String(f.what), QString());
        }
    }
}

void ConnectDialog::saveBookmark()
{
    if (m_host->text().trimmed().isEmpty()) { m_host->setFocus(); return; }
    RemoteUi::Bookmark b = bookmark();
    QList<RemoteUi::Bookmark> list = RemoteUi::bookmarks();
    bool replaced = false;
    for (auto& x : list)
        if ((!b.id.isEmpty() && x.id == b.id) || (b.id.isEmpty() && x.name == b.name)) {
            if (b.id.isEmpty()) b.id = x.id;
            x = b;
            replaced = true;
        }
    if (!replaced) {
        b.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        list.append(b);
    }
    RemoteUi::saveBookmarks(list);
    // old files had no ids: the saved list now has them
    for (const auto& x : RemoteUi::bookmarks()) if (x.name == b.name && x.url == b.url) b.id = x.id;
    m_id = b.id;
    applySecrets(b);
    m_password->clear();
    m_passphrase->clear();
    fillList();
    selectBookmark(b.name);
}

void ConnectDialog::deleteBookmark()
{
    QListWidgetItem* it = m_list->currentItem();
    if (!it) return;
    const QString id = it->data(Qt::UserRole).toString();
    QList<RemoteUi::Bookmark> list = RemoteUi::bookmarks();
    for (int i = list.size() - 1; i >= 0; --i) {
        if (list[i].id != id) continue;
        Secrets::remove(RemoteUi::secretKey(list[i], "password"));
        Secrets::remove(RemoteUi::secretKey(list[i], "passphrase"));
        list.removeAt(i);
    }
    RemoteUi::saveBookmarks(list);
    m_id.clear();
    fillList();
}
