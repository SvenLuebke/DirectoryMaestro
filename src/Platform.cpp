// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Platform.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QCoreApplication>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <memory>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <knownfolders.h>
#  include <shlobj.h>
#  include <winnetwk.h>
#  include <string>
#else
#  include <sys/stat.h>
#endif

namespace Platform {

static Qt::CaseSensitivity pathCase()
{
#ifdef Q_OS_WIN
    return Qt::CaseInsensitive;
#else
    return Qt::CaseSensitive;
#endif
}

bool isElevated()
{
#ifdef Q_OS_WIN
    static const bool elevated = [] {
        HANDLE token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
        TOKEN_ELEVATION e{};
        DWORD size = 0;
        const bool ok = GetTokenInformation(token, TokenElevation, &e, sizeof(e), &size) && e.TokenIsElevated;
        CloseHandle(token);
        return ok;
    }();
    return elevated;
#else
    return qEnvironmentVariableIsSet("DIRMAESTRO_TEST_ELEVATED");   // lets the tests show the hint
#endif
}

/// Lets another process (the running Directory Maestro) put its window in front of this start's (Windows only).
void allowForegroundFromOthers()
{
#ifdef Q_OS_WIN
    AllowSetForegroundWindow(ASFW_ANY);
#endif
}

QString elevationBlockedTarget(int x, int y)
{
#ifdef Q_OS_WIN
    HWND w = WindowFromPoint(POINT{x, y});
    if (!w) return {};
    w = GetAncestor(w, GA_ROOT);
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (!pid || pid == GetCurrentProcessId()) return {};
    HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) return {};
    wchar_t buf[MAX_PATH];
    DWORD len = MAX_PATH;
    const QString exe = QueryFullProcessImageNameW(proc, 0, buf, &len) ? QFileInfo(QString::fromWCharArray(buf, int(len))).fileName()
                                                                      : QString();
    bool elevated = false;
    HANDLE token = nullptr;
    if (OpenProcessToken(proc, TOKEN_QUERY, &token)) {
        TOKEN_ELEVATION e{};
        DWORD size = 0;
        elevated = GetTokenInformation(token, TokenElevation, &e, sizeof(e), &size) && e.TokenIsElevated;
        CloseHandle(token);
    } else {
        elevated = GetLastError() == ERROR_ACCESS_DENIED && !isElevated();   // a normal program may not look into an elevated one
    }
    CloseHandle(proc);
    return elevated != isElevated() ? (exe.isEmpty() ? QStringLiteral("?") : exe) : QString();
#else
    Q_UNUSED(x);
    Q_UNUSED(y);
    return qEnvironmentVariable("DIRMAESTRO_TEST_ELEVATED_TARGET");   // lets the tests show the hint
#endif
}

bool pathsEqual(const QString& a, const QString& b)
{
    return QString::compare(QDir::cleanPath(a), QDir::cleanPath(b), pathCase()) == 0;
}

bool isInside(const QString& child, const QString& parent)
{
    QString p = QDir::cleanPath(parent);
    if (!p.endsWith(QLatin1Char('/'))) p += QLatin1Char('/');
    return QDir::cleanPath(child).startsWith(p, pathCase());
}

#ifdef Q_OS_WIN

QString attributeString(const QFileInfo& fi)
{
    const QString native = QDir::toNativeSeparators(fi.absoluteFilePath());
    const DWORD a = GetFileAttributesW(reinterpret_cast<LPCWSTR>(native.utf16()));
    if (a == INVALID_FILE_ATTRIBUTES) return QStringLiteral("----");
    QString s;
    s += (a & FILE_ATTRIBUTE_ARCHIVE)  ? 'a' : '-';
    s += (a & FILE_ATTRIBUTE_READONLY) ? 'r' : '-';
    s += (a & FILE_ATTRIBUTE_HIDDEN)   ? 'h' : '-';
    s += (a & FILE_ATTRIBUTE_SYSTEM)   ? 's' : '-';
    return s;
}

// "c:" for drive paths, "//server/share" for UNC paths. (Mounted folders / junctions are not detected.)
static QString volumeKey(const QString& path)
{
    const QString p = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    if (p.startsWith(QLatin1String("//"))) {
        const QStringList seg = p.mid(2).split(QLatin1Char('/'), Qt::SkipEmptyParts);
        return (QStringLiteral("//") + seg.value(0) + QLatin1Char('/') + seg.value(1)).toLower();
    }
    return p.left(2).toLower();
}

bool sameFilesystem(const QString& a, const QString& b)
{
    return volumeKey(a) == volumeKey(b);
}

#else  // POSIX

QString attributeString(const QFileInfo& fi)
{
    const auto p = fi.permissions();
    QString s;
    s += fi.isSymLink() ? 'l' : fi.isDir() ? 'd' : '-';
    s += (p & QFileDevice::ReadOwner)  ? 'r' : '-';
    s += (p & QFileDevice::WriteOwner) ? 'w' : '-';
    s += (p & QFileDevice::ExeOwner)   ? 'x' : '-';
    s += (p & QFileDevice::ReadGroup)  ? 'r' : '-';
    s += (p & QFileDevice::WriteGroup) ? 'w' : '-';
    s += (p & QFileDevice::ExeGroup)   ? 'x' : '-';
    s += (p & QFileDevice::ReadOther)  ? 'r' : '-';
    s += (p & QFileDevice::WriteOther) ? 'w' : '-';
    s += (p & QFileDevice::ExeOther)   ? 'x' : '-';
    return s;
}

bool sameFilesystem(const QString& a, const QString& b)
{
    struct stat sa, sb;
    if (::stat(QFile::encodeName(a).constData(), &sa) != 0) return false;
    if (::stat(QFile::encodeName(b).constData(), &sb) != 0) return false;
    return sa.st_dev == sb.st_dev;
}

#endif

bool isNetworkPath(const QString& path)
{
#ifdef Q_OS_WIN
    const QString p = QDir::fromNativeSeparators(path);
    if (p.startsWith(QLatin1String("//"))) return true;
    if (p.size() >= 2 && p.at(1) == QLatin1Char(':') && p.at(0).isLetter()) {
        const std::wstring root = p.left(2).toStdWString() + L"\\";
        return GetDriveTypeW(root.c_str()) == DRIVE_REMOTE;
    }
#else
    Q_UNUSED(path)
#endif
    return false;
}

// ------------------------------------------------------------------ known folders ("shell:Downloads")

namespace {
QString squeezed(const QString& name) { return name.simplified().remove(QLatin1Char(' ')).toLower(); }

#ifdef Q_OS_WIN
struct Known { const char* name; const KNOWNFOLDERID* id; };
// The names as Explorer's "shell:" knows them; a few common other spellings as well.
const Known kKnown[] = {
    {"Desktop", &FOLDERID_Desktop},            {"Documents", &FOLDERID_Documents},
    {"Downloads", &FOLDERID_Downloads},        {"Pictures", &FOLDERID_Pictures},
    {"Music", &FOLDERID_Music},                {"Videos", &FOLDERID_Videos},
    {"Profile", &FOLDERID_Profile},            {"AppData", &FOLDERID_RoamingAppData},
    {"Local AppData", &FOLDERID_LocalAppData}, {"LocalLow AppData", &FOLDERID_LocalAppDataLow},
    {"OneDrive", &FOLDERID_SkyDrive},          {"Camera Roll", &FOLDERID_CameraRoll},
    {"Screenshots", &FOLDERID_Screenshots},    {"Saved Games", &FOLDERID_SavedGames},
    {"Favorites", &FOLDERID_Favorites},        {"Links", &FOLDERID_Links},
    {"Recent", &FOLDERID_Recent},              {"SendTo", &FOLDERID_SendTo},
    {"Startup", &FOLDERID_Startup},            {"Start Menu", &FOLDERID_StartMenu},
    {"Programs", &FOLDERID_Programs},          {"Templates", &FOLDERID_Templates},
    {"Fonts", &FOLDERID_Fonts},                {"Public", &FOLDERID_Public},
    {"ProgramFiles", &FOLDERID_ProgramFiles},  {"ProgramFilesX86", &FOLDERID_ProgramFilesX86},
    {"Windows", &FOLDERID_Windows},            {"System", &FOLDERID_System},
    {"Common Startup", &FOLDERID_CommonStartup},
};
const KNOWNFOLDERID* knownId(const QString& key)
{
    static const QHash<QString, const KNOWNFOLDERID*> extra{   // older shell names, plain spellings
        {"personal", &FOLDERID_Documents},  {"mydocuments", &FOLDERID_Documents}, {"mypictures", &FOLDERID_Pictures},
        {"photos", &FOLDERID_Pictures},     {"mymusic", &FOLDERID_Music},         {"myvideo", &FOLDERID_Videos},
        {"userprofile", &FOLDERID_Profile}, {"home", &FOLDERID_Profile},          {"roamingappdata", &FOLDERID_RoamingAppData},
        {"localappdata", &FOLDERID_LocalAppData}, {"programfilesx64", &FOLDERID_ProgramFiles}};
    for (const Known& k : kKnown)
        if (squeezed(QLatin1String(k.name)) == key) return k.id;
    return extra.value(key, nullptr);
}
#else
QString xdg(const QString& key)
{
    using SP = QStandardPaths;
    static const QHash<QString, SP::StandardLocation> map{
        {"desktop", SP::DesktopLocation},   {"documents", SP::DocumentsLocation}, {"personal", SP::DocumentsLocation},
        {"downloads", SP::DownloadLocation}, {"pictures", SP::PicturesLocation},  {"photos", SP::PicturesLocation},
        {"music", SP::MusicLocation},       {"videos", SP::MoviesLocation},       {"profile", SP::HomeLocation},
        {"home", SP::HomeLocation},         {"appdata", SP::GenericConfigLocation}, {"localappdata", SP::GenericDataLocation},
        {"templates", SP::TemplatesLocation}, {"public", SP::PublicShareLocation}};
    const auto it = map.constFind(key);
    return it == map.constEnd() ? QString() : SP::writableLocation(*it);
}
#endif
} // namespace

QString knownFolder(const QString& name)
{
    const QString key = squeezed(name);
    if (key.isEmpty()) return {};
    if (key == QLatin1String("temp") || key == QLatin1String("tmp")) return QDir::tempPath();
#ifdef Q_OS_WIN
    const KNOWNFOLDERID* id = knownId(key);
    if (!id) return {};
    PWSTR p = nullptr;
    QString out;
    if (SUCCEEDED(SHGetKnownFolderPath(*id, KF_FLAG_DEFAULT, nullptr, &p)) && p)
        out = QDir::fromNativeSeparators(QString::fromWCharArray(p));
    CoTaskMemFree(p);
    return out;
#else
    return xdg(key);
#endif
}

QStringList knownFolderNames()
{
    QStringList out;
#ifdef Q_OS_WIN
    for (const Known& k : kKnown) out << QLatin1String(k.name);
#else
    out << "Desktop" << "Documents" << "Downloads" << "Pictures" << "Music" << "Videos" << "Profile"
        << "AppData" << "Local AppData" << "Templates" << "Public";
#endif
    out << QStringLiteral("Temp");
    return out;
}


// ------------------------------------------------------------------ drive letters for shares

QString driveForShare(const QString& share, QString* error)
{
#ifdef Q_OS_WIN
    const QString want = QDir::toNativeSeparators(share);
    // a letter that already points there
    const DWORD used = GetLogicalDrives();
    for (wchar_t c = L'A'; c <= L'Z'; ++c) {
        if (!(used & (1u << (c - L'A')))) continue;
        const wchar_t local[3] = {c, L':', 0};
        wchar_t remote[1024];
        DWORD n = 1024;
        if (WNetGetConnectionW(local, remote, &n) == NO_ERROR
            && QString::fromWCharArray(remote).compare(want, Qt::CaseInsensitive) == 0)
            return QString(QChar(c)) + QLatin1Char(':');
    }
    // the last free letter (from Z: down, as Explorer's Map Network Drive)
    for (wchar_t c = L'Z'; c >= L'D'; --c) {
        if (used & (1u << (c - L'A'))) continue;
        wchar_t local[3] = {c, L':', 0};
        std::wstring remote = want.toStdWString();
        NETRESOURCEW nr = {};
        nr.dwType = RESOURCETYPE_DISK;
        nr.lpLocalName = local;
        nr.lpRemoteName = remote.data();
        const DWORD rc = WNetAddConnection2W(&nr, nullptr, nullptr, 0);   // not remembered after sign-out
        if (rc == NO_ERROR) return QString(QChar(c)) + QLatin1Char(':');
        if (rc == ERROR_ALREADY_ASSIGNED || rc == ERROR_DEVICE_ALREADY_REMEMBERED) continue;
        if (error) {
            wchar_t* msg = nullptr;
            FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                           nullptr, rc, 0, reinterpret_cast<wchar_t*>(&msg), 0, nullptr);
            *error = msg ? QString::fromWCharArray(msg).trimmed() : QString::number(rc);
            LocalFree(msg);
        }
        return {};
    }
    if (error) *error = QStringLiteral("no free drive letter");
    return {};
#else
    Q_UNUSED(share);
    if (error) error->clear();
    return {};
#endif
}

// ---------------------------------------------------------------- starting with the login

/// The program the login entry starts: the AppImage when Directory Maestro runs from one (Linux; the program
/// inside it lives in a folder that is gone after the run), else this program file. Native separators.
QString autostartProgram()
{
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    return QDir::toNativeSeparators(!appImage.isEmpty() ? appImage : QCoreApplication::applicationFilePath());
}

/// The entry's command split into program and arguments (Autostart::on stays false for an empty one).
static Autostart fromCommand(const QStringList& parts)
{
    Autostart a;
    if (parts.isEmpty() || parts.first().isEmpty()) return a;
    a.on = true;
    a.program = QDir::toNativeSeparators(parts.first());
    a.args = parts.mid(1);
    return a;
}

#ifdef Q_OS_WIN
/// The name of Directory Maestro's value under the Run key.
static const QString kRunValue = QStringLiteral("Directory Maestro");

/// The Run key of the current user, or in test mode an INI file in the test folders that stands in for it.
static std::unique_ptr<QSettings> runKey()
{
    if (QStandardPaths::isTestModeEnabled())
        return std::make_unique<QSettings>(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                                               + QStringLiteral("/autostart-run.ini"), QSettings::IniFormat);
    return std::make_unique<QSettings>(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"),
                                       QSettings::NativeFormat);
}

/// What the Run key has for Directory Maestro (Windows).
Autostart autostart() { return fromCommand(QProcess::splitCommand(runKey()->value(kRunValue).toString())); }

/// Writes (on) or removes the Run value: "program" and args. False and *error when the key cannot be written.
/// Example: setAutostart(true, {"--autostart"})
bool setAutostart(bool on, const QStringList& args, QString* error)
{
    auto key = runKey();
    if (on) key->setValue(kRunValue, QLatin1Char('"') + autostartProgram() + QLatin1Char('"')
                                         + (args.isEmpty() ? QString() : QLatin1Char(' ') + args.join(QLatin1Char(' '))));
    else key->remove(kRunValue);
    key->sync();
    if (key->status() != QSettings::NoError) {
        if (error) *error = QCoreApplication::translate("Platform", "The entry for starting with Windows could not be written");
        return false;
    }
    return true;
}
#else
/// Writes `text` to `file` (its folder is made); false and *error when that fails.
static bool writeText(const QString& file, const QString& text, QString* error)
{
    QDir().mkpath(QFileInfo(file).path());
    QSaveFile f(file);
    if (f.open(QIODevice::WriteOnly) && f.write(text.toUtf8()) >= 0 && f.commit()) return true;
    if (error) *error = QCoreApplication::translate("Platform", "%1 could not be written: %2").arg(file, f.errorString());
    return false;
}

/// The entry's file: macOS ~/Library/LaunchAgents/directorymaestro.login.plist, else
/// <XDG config>/autostart/directorymaestro.desktop; in test mode both in the test folders.
static QString entryFile()
{
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
#  ifdef Q_OS_MACOS
    const QString dir = QStandardPaths::isTestModeEnabled() ? config + QStringLiteral("/LaunchAgents")
                                                           : QDir::homePath() + QStringLiteral("/Library/LaunchAgents");
    return dir + QStringLiteral("/directorymaestro.login.plist");
#  else
    return config + QStringLiteral("/autostart/directorymaestro.desktop");
#  endif
}

#  ifdef Q_OS_MACOS
/// Text in an XML file (the LaunchAgent).
static QString xmlEscaped(const QString& s) { return s.toHtmlEscaped(); }
#  endif

#  ifndef Q_OS_MACOS
/// A .desktop file's text that starts program with args, plus the lines `extra` (each ending in "\n"). Used for
/// the login entry and for opening folders.
static QString desktopEntry(const QString& program, const QStringList& args, const QString& extra)
{
    QString exec = QLatin1Char('"') + program + QLatin1Char('"');   // read back with QProcess::splitCommand
    for (const QString& a : args) exec += QLatin1Char(' ') + a;
    return QStringLiteral("[Desktop Entry]\nType=Application\nName=Directory Maestro\nExec=%1\n"
                          "Icon=directorymaestro\n").arg(exec) + extra;
}

/// The value of `key` in a .desktop file's text ("" when it has none).
static QString desktopValue(const QString& text, const QString& key)
{
    return QRegularExpression(QStringLiteral("^%1=(.*)$").arg(QRegularExpression::escape(key)),
                              QRegularExpression::MultilineOption).match(text).captured(1).trimmed();
}
#  endif

/// The entry file's text for program with args.
static QString entryText(const QString& program, const QStringList& args)
{
#  ifdef Q_OS_MACOS
    QString list = QStringLiteral("    <string>%1</string>\n").arg(xmlEscaped(program));
    for (const QString& a : args) list += QStringLiteral("    <string>%1</string>\n").arg(xmlEscaped(a));
    return QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                          "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                          "<plist version=\"1.0\">\n<dict>\n"
                          "  <key>Label</key><string>directorymaestro.login</string>\n"
                          "  <key>ProgramArguments</key>\n  <array>\n%1  </array>\n"
                          "  <key>RunAtLoad</key><true/>\n"
                          "</dict>\n</plist>\n").arg(list);
#  else
    return desktopEntry(program, args, QStringLiteral("X-GNOME-Autostart-enabled=true\n"));
#  endif
}

/// What the entry file has for Directory Maestro (Linux, macOS).
Autostart autostart()
{
    QFile f(entryFile());
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QString text = QString::fromUtf8(f.readAll());
#  ifdef Q_OS_MACOS
    QStringList parts;
    const QString array = QRegularExpression(QStringLiteral("<key>ProgramArguments</key>\\s*<array>(.*?)</array>"),
                                             QRegularExpression::DotMatchesEverythingOption).match(text).captured(1);
    auto it = QRegularExpression(QStringLiteral("<string>(.*?)</string>")).globalMatch(array);
    while (it.hasNext()) {
        QString s = it.next().captured(1);
        parts << s.replace(QStringLiteral("&lt;"), QStringLiteral("<")).replace(QStringLiteral("&gt;"), QStringLiteral(">"))
                  .replace(QStringLiteral("&quot;"), QStringLiteral("\"")).replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    }
    return fromCommand(parts);
#  else
    return fromCommand(QProcess::splitCommand(desktopValue(text, QStringLiteral("Exec"))));
#  endif
}

/// Writes (on) or removes the entry file for program and args. False and *error when it cannot be written.
/// Example: setAutostart(true, {"--autostart"})
bool setAutostart(bool on, const QStringList& args, QString* error)
{
    const QString file = entryFile();
    if (!on) {
        if (!QFile::exists(file) || QFile::remove(file)) return true;
        if (error) *error = QCoreApplication::translate("Platform", "%1 could not be removed").arg(file);
        return false;
    }
    return writeText(file, entryText(autostartProgram(), args), error);
}
#endif

// ---------------------------------------------------------------- opening folders

#if defined(Q_OS_WIN)
/// The verb Directory Maestro adds to folders and drives, under `HKCU\Software\Classes\<Directory|Drive>\shell`.
static const QString kFolderVerb = QStringLiteral("DirectoryMaestro");
/// Win+E: "This PC"'s command for a new window (an own one under HKCU overrides Explorer's).
static const QString kWinEKey = QStringLiteral("CLSID/{52205fd8-5dfb-447d-801a-d0b52f2e83e1}");
static const QString kWinECommand = kWinEKey + QStringLiteral("/shell/opennewwindow/command");

/// `HKCU\Software\Classes`, or in test mode an INI file in the test folders that stands in for it.
static std::unique_ptr<QSettings> classesKey()
{
    if (QStandardPaths::isTestModeEnabled())
        return std::make_unique<QSettings>(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                                               + QStringLiteral("/folder-handler.ini"), QSettings::IniFormat);
    return std::make_unique<QSettings>(QStringLiteral("HKEY_CURRENT_USER\\Software\\Classes"), QSettings::NativeFormat);
}

/// Removes `group` of `key` when it has neither values nor subkeys left (an empty key under HKCU would hide
/// the values of the system's one).
static void removeIfEmpty(QSettings& key, const QString& group)
{
    key.beginGroup(group);
    const bool empty = key.childKeys().isEmpty() && key.childGroups().isEmpty();
    key.endGroup();
    if (empty) key.remove(group);
}

/// Opening folders: available on Windows.
bool folderHandlerSupported() { return true; }

/// Whether folders open with Directory Maestro, and with which program file (Windows).
FolderHandler folderHandler()
{
    auto key = classesKey();
    FolderHandler h;
    h.on = key->value(QStringLiteral("Directory/shell/Default")).toString() == kFolderVerb;
    const QStringList cmd = QProcess::splitCommand(key->value(QStringLiteral("Directory/shell/%1/command/Default").arg(kFolderVerb)).toString());
    if (h.on && !cmd.isEmpty()) h.program = QDir::toNativeSeparators(cmd.first());
    return h;
}

/// Whether the entries for opening folders are there (Windows: the same as folderHandler().on).
bool folderHandlerInstalled() { return folderHandler().on; }

/// Makes folders, drives and Win+E open in this program (on), or gives them back to what opened them before
/// (off; the earlier default verbs are kept beside Directory Maestro's own). Explorer learns of it at once.
/// False and *error when the key cannot be written.
bool setFolderHandler(bool on, QString* error)
{
    auto key = classesKey();
    const QString program = QLatin1Char('"') + autostartProgram() + QLatin1Char('"');
    const QString previous = QStringLiteral("Directory/shell/%1/PreviousWinE").arg(kFolderVerb);
    if (on) {
        if (key->value(kWinECommand + QStringLiteral("/Default")).toString() != program && key->contains(kWinECommand + QStringLiteral("/Default")))
            key->setValue(previous, key->value(kWinECommand + QStringLiteral("/Default")));
        for (const QString cls : {QStringLiteral("Directory"), QStringLiteral("Drive")}) {
            const QString shell = cls + QStringLiteral("/shell/");
            if (key->value(shell + QStringLiteral("Default")).toString() != kFolderVerb && key->contains(shell + QStringLiteral("Default")))
                key->setValue(shell + kFolderVerb + QStringLiteral("/PreviousDefault"), key->value(shell + QStringLiteral("Default")));
            key->setValue(shell + kFolderVerb + QStringLiteral("/Default"), QCoreApplication::translate("Platform", "Open in Directory Maestro"));
            key->setValue(shell + kFolderVerb + QStringLiteral("/command/Default"), program + QStringLiteral(" \"%1\""));
            key->setValue(shell + QStringLiteral("Default"), kFolderVerb);
        }
        key->setValue(kWinECommand + QStringLiteral("/Default"), program);
        key->setValue(kWinECommand + QStringLiteral("/DelegateExecute"), QString(""));
    } else {
        const QString winE = key->value(previous).toString();
        for (const QString cls : {QStringLiteral("Directory"), QStringLiteral("Drive")}) {
            const QString shell = cls + QStringLiteral("/shell/");
            const QString before = shell + kFolderVerb + QStringLiteral("/PreviousDefault");
            if (key->contains(before)) key->setValue(shell + QStringLiteral("Default"), key->value(before));
            else if (key->value(shell + QStringLiteral("Default")).toString() == kFolderVerb) key->remove(shell + QStringLiteral("Default"));
            key->remove(shell + kFolderVerb);
            removeIfEmpty(*key, cls + QStringLiteral("/shell"));
            removeIfEmpty(*key, cls);
        }
        if (QProcess::splitCommand(key->value(kWinECommand + QStringLiteral("/Default")).toString()).value(0).compare(
                autostartProgram(), Qt::CaseInsensitive) == 0
            || key->value(kWinECommand + QStringLiteral("/Default")).toString() == program) {
            if (!winE.isEmpty()) {
                key->setValue(kWinECommand + QStringLiteral("/Default"), winE);
            } else {
                key->remove(kWinEKey + QStringLiteral("/shell/opennewwindow"));
                removeIfEmpty(*key, kWinEKey + QStringLiteral("/shell"));
                removeIfEmpty(*key, kWinEKey);
            }
        }
    }
    key->sync();
    if (key->status() != QSettings::NoError) {
        if (error) *error = QCoreApplication::translate("Platform", "The entries for opening folders could not be written");
        return false;
    }
    if (!QStandardPaths::isTestModeEnabled()) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
}
#elif defined(Q_OS_MACOS)
/// Opening folders: not on macOS (Finder cannot be replaced this way).
bool folderHandlerSupported() { return false; }
/// Never on macOS.
FolderHandler folderHandler() { return {}; }
/// Never on macOS.
bool folderHandlerInstalled() { return false; }
/// Not possible on macOS: false and *error, except for turning it off.
bool setFolderHandler(bool on, QString* error)
{
    if (on && error) *error = QCoreApplication::translate("Platform", "Not possible on macOS");
    return !on;
}
#else
/// The name of Directory Maestro's own .desktop file for opening folders.
static const QString kFolderDesktop = QStringLiteral("directorymaestro-folders.desktop");

/// <XDG data>/applications/directorymaestro-folders.desktop (in test mode in the test folders).
static QString folderDesktopFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/applications/") + kFolderDesktop;
}

/// <XDG data>/dbus-1/services/org.freedesktop.FileManager1.service: D-Bus starts Directory Maestro for "Show in
/// folder" when it does not run (one of the user's own goes before the system's).
static QString fileManagerServiceFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
           + QStringLiteral("/dbus-1/services/org.freedesktop.FileManager1.service");
}

/// The file in the test folders that stands in for the desktop's default for folders (test mode).
static QString testMimeFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/folder-handler-mime.txt");
}

/// The .desktop file that opens folders now ("xdg-mime query default inode/directory").
static QString folderDefault()
{
    if (QStandardPaths::isTestModeEnabled()) {
        QFile f(testMimeFile());
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
    }
    QProcess p;
    p.start(QStringLiteral("xdg-mime"), {QStringLiteral("query"), QStringLiteral("default"), QStringLiteral("inode/directory")});
    if (!p.waitForFinished(5000)) return {};
    return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
}

/// Makes `desktop` the default for folders ("xdg-mime default <desktop> inode/directory").
static bool setFolderDefault(const QString& desktop, QString* error)
{
    if (QStandardPaths::isTestModeEnabled()) return writeText(testMimeFile(), desktop, error);
    QProcess p;
    p.start(QStringLiteral("xdg-mime"), {QStringLiteral("default"), desktop, QStringLiteral("inode/directory")});
    if (p.waitForFinished(10000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) return true;
    if (error) *error = QCoreApplication::translate("Platform", "xdg-mime (from xdg-utils) could not set the program for folders");
    return false;
}

/// Opening folders: on Linux and the other systems with XDG desktops.
bool folderHandlerSupported() { return true; }

/// Whether folders open with Directory Maestro (its .desktop file is the default), and with which program file.
FolderHandler folderHandler()
{
    QFile f(folderDesktopFile());
    if (!f.open(QIODevice::ReadOnly) || folderDefault() != kFolderDesktop) return {};
    FolderHandler h;
    const QStringList cmd = QProcess::splitCommand(desktopValue(QString::fromUtf8(f.readAll()), QStringLiteral("Exec")));
    h.on = !cmd.isEmpty();
    if (h.on) h.program = QDir::toNativeSeparators(cmd.first());
    return h;
}

/// Whether Directory Maestro's files for opening folders are there (no xdg-mime call: for the start).
bool folderHandlerInstalled() { return QFileInfo::exists(fileManagerServiceFile()); }

/// Makes folders open in this program (on): its own .desktop file (not in the menus), made the default for
/// inode/directory, and the D-Bus activation file for "Show in folder". Off: the default before (kept in the
/// .desktop file) comes back and both files go. False and *error when something cannot be written.
bool setFolderHandler(bool on, QString* error)
{
    const QString desktop = folderDesktopFile(), service = fileManagerServiceFile();
    QString previous;
    {
        QFile f(desktop);
        if (f.open(QIODevice::ReadOnly)) previous = desktopValue(QString::fromUtf8(f.readAll()), QStringLiteral("X-DirectoryMaestro-Previous"));
    }
    if (on) {
        const QString now = folderDefault();
        if (!now.isEmpty() && now != kFolderDesktop) previous = now;
        const QString extra = QStringLiteral("NoDisplay=true\nMimeType=inode/directory;\n")
                              + (previous.isEmpty() ? QString() : QStringLiteral("X-DirectoryMaestro-Previous=%1\n").arg(previous));
        const QString program = autostartProgram();
        return writeText(desktop, desktopEntry(program, {QStringLiteral("%f")}, extra), error)
               && writeText(service, QStringLiteral("[D-BUS Service]\nName=org.freedesktop.FileManager1\nExec=\"%1\" --file-manager-service\n").arg(program), error)
               && setFolderDefault(kFolderDesktop, error);
    }
    bool ok = true;
    if (folderDefault() == kFolderDesktop && !previous.isEmpty()) ok = setFolderDefault(previous, error);
    for (const QString& f : {desktop, service})
        if (QFile::exists(f) && !QFile::remove(f)) {
            if (error) *error = QCoreApplication::translate("Platform", "%1 could not be removed").arg(f);
            ok = false;
        }
    return ok;
}
#endif

} // namespace Platform
