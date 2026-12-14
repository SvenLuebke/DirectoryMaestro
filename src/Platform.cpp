#include "Platform.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QStandardPaths>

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

} // namespace Platform
