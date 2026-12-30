// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Archive.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLibrary>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>
#include <cstring>
#include <cwchar>
#include <memory>
#include <optional>
#include <vector>
#ifndef _WIN32
#include <langinfo.h>
#include <locale.h>
#endif

// ======================================================================= paths

namespace Vfs {

/// find results ("find:<n>", FindResults): their name and folder come from there (not linked into this library)
static QString (*g_resultsName)(const QString&) = nullptr;
static QString (*g_resultsRoot)(const QString&) = nullptr;
/// Whether path is a find result place ("find:<n>", see FindResults.h).
static bool isResults(const QString& path) { return path.startsWith(QLatin1String("find:")); }

/// find results (FindResults) tell how they are named and where Up goes (set once by FindResults)
void setResultsHooks(QString (*name)(const QString&), QString (*root)(const QString&))
{
    g_resultsName = name;
    g_resultsRoot = root;
}

/// Whether path is shown through RemoteModel, not the local file system: sftp://, find results, inside an archive.
/// Example: isVirtual("C:/a/b.zip/docs") is true, isVirtual("C:/a") false
bool isVirtual(const QString& path) { return Remote::isRemote(path) || isResults(path) || Archive::isInside(path); }

/// The folder above path, of any kind ("" at a root). Find results: the folder searched.
/// Example: parentOf("C:/a/b") == "C:/a", parentOf("C:/a") == "C:/", parentOf("C:/") == ""
/// "/a/b" -> "/a", "/a" -> "/", "C:/a" -> "C:/", "/" -> ""
QString parentOf(const QString& path)
{
    if (Remote::isRemote(path)) return Remote::parentOf(path);
    if (isResults(path)) return g_resultsRoot ? g_resultsRoot(path) : QString();   // Up from find results: the folder searched
    QString p = QDir::fromNativeSeparators(path);
    while (p.size() > 1 && p.endsWith('/') && !(p.size() == 3 && p.at(1) == ':')) p.chop(1);
    const int s = p.lastIndexOf('/');
    if (s < 0 || p == QLatin1String("/") || (p.size() == 3 && p.at(1) == ':')) return {};
    if (s == 0) return QStringLiteral("/");
    if (s == 2 && p.at(1) == ':') return p.left(3);
    return p.left(s);
}

/// The last part of path (the host at a server's root; find results: their name).
/// Example: fileName("C:/a/b.txt") == "b.txt"
QString fileName(const QString& path)
{
    if (Remote::isRemote(path)) return Remote::fileName(path);
    if (isResults(path)) return g_resultsName ? g_resultsName(path) : path;
    QString p = QDir::fromNativeSeparators(path);
    while (p.size() > 1 && p.endsWith('/')) p.chop(1);
    return p.mid(p.lastIndexOf('/') + 1);
}

/// dir + "/" + name, without a double slash. Example: join("sftp://h/x", "y") == "sftp://h/x/y"
QString join(const QString& dir, const QString& name)
{
    return dir.endsWith('/') ? dir + name : dir + '/' + name;
}

/// A path as the person reads it: an `sftp://` address as it is, any other path (also one inside an archive)
/// with the system's separators. Example (Windows): shownPath("D:/a/b") == `D:\a\b`
QString shownPath(const QString& path)
{
    return Remote::isRemote(path) ? path : QDir::toNativeSeparators(path);
}

} // namespace Vfs

// ======================================================================= shared parts

namespace Archive {
namespace {


/// One entry of an archive's tree.
struct Node {
    QString name;
    bool isDir = false;
    int index = -1;            // the library's item number; -1 = implicit folder
    qint64 size = 0;
    QDateTime modified;
    uint perms = 0;
};

struct Index {
    QString library;           // who read it, and who extracts from it
    QString openPath;          // the file the library reads (the inner .tar of a .tar.gz)
    qint64 size = 0;
    QDateTime mtime;
    QHash<QString, QList<Node>> dirs;   // "" = root
    QHash<QString, Node> all;           // by full inner path
};

/// Adds one item; the folders on its path exist even when the archive has no entry for them.
void addNode(Index& idx, QString path, Node node)
{
    path.replace('\\', '/');
    const QStringList parts = path.split('/', Qt::SkipEmptyParts);
    QStringList clean;
    for (const QString& s : parts) {
        if (s == QLatin1String(".")) continue;
        if (s == QLatin1String("..")) return;   // never anything outside the archive
        clean << s;
    }
    if (clean.isEmpty()) return;
    path = clean.join('/');
    QString dir;
    for (int k = 0; k + 1 < clean.size(); ++k) {
        const QString sub = dir.isEmpty() ? clean[k] : dir + '/' + clean[k];
        if (!idx.all.contains(sub)) {
            Node d;
            d.name = clean[k];
            d.isDir = true;
            d.perms = 0755;
            idx.all.insert(sub, d);
            idx.dirs[dir].append(d);
        }
        dir = sub;
    }
    node.name = clean.last();
    QList<Node>& siblings = idx.dirs[dir];
    const auto old = std::find_if(siblings.begin(), siblings.end(), [&](const Node& x) { return x.name == node.name; });
    if (old != siblings.end()) {
        if (old->isDir == node.isDir) *old = node;   // explicit folder entry (its date), or a later copy of a file
        else if (!old->isDir) *old = node;
    } else {
        siblings.append(node);
    }
    const auto it = idx.all.constFind(path);
    if (it == idx.all.constEnd() || it->isDir == node.isDir || !it->isDir) idx.all.insert(path, node);
}

/// A Windows FILETIME (100 ns steps since 1601) as a date and time; 0 gives an invalid one. Used for both libraries.
QDateTime fromFileTime(quint64 ft)   // 100 ns since 1601
{
    return ft ? QDateTime::fromMSecsSinceEpoch(qint64(ft / 10000) - 11644473600000LL) : QDateTime();
}

/// Passwords: asked once per archive, kept in memory until Directory Maestro quits.
QMutex g_pwMutex;
QHash<QString, QString> g_passwords;

/// The password of an archive: the one typed before, else asked through Remote::prompter() (the dialog) and
/// kept in memory. nullopt when the person cancels. Called on worker threads by both libraries.
std::optional<QString> askPassword(const QString& archive)
{
    {
        QMutexLocker l(&g_pwMutex);
        const auto it = g_passwords.constFind(archive);
        if (it != g_passwords.constEnd()) return *it;
    }
    auto p = Remote::prompter();
    if (!p) return std::nullopt;
    const auto a = p->ask(QCoreApplication::translate("Archive", "Archive password"), QCoreApplication::translate("Archive", "Password for %1:").arg(QFileInfo(archive).fileName()), true);
    if (!a) return std::nullopt;
    QMutexLocker l(&g_pwMutex);
    g_passwords.insert(archive, *a);
    return a;
}

/// Forgets the password of one archive (it was wrong): the next try asks again.
void forgetPassword(const QString& archive)
{
    QMutexLocker l(&g_pwMutex);
    g_passwords.remove(archive);
}

/// Index cache: the last few archives, checked against size and date.
QMutex g_cacheMutex;
QHash<QString, std::shared_ptr<Index>> g_cache;
QList<QString> g_cacheOrder;

/// An index may own an unpacked inner file (the .tar of a .tar.gz): it goes with the index.
void dropIndex(const std::shared_ptr<Index>& idx, const QString& archive)
{
    if (idx && idx->openPath != archive) QFile::remove(idx->openPath);
}

/// Drops every cached archive index (and the unpacked inner files): after the libraries or the extension
/// mapping changed (setLibraryPath, setHandlers).
void clearCache()
{
    QMutexLocker l(&g_cacheMutex);
    for (auto it = g_cache.constBegin(); it != g_cache.constEnd(); ++it) dropIndex(*it, it.key());
    g_cache.clear();
    g_cacheOrder.clear();
}

/// Set in Preferences
QMutex g_cfgMutex;
QHash<QString, QString> g_libOverride;
QMap<QString, QString> g_handlers;
bool g_handlersSet = false;

/// The library file set for id in Preferences > Archives ("" = search the usual places).
QString overrideFor(const QString& id)
{
    QMutexLocker l(&g_cfgMutex);
    return g_libOverride.value(id);
}

/// A library loader: the first candidate that loads and passes `check` wins. Never unloaded: objects
/// it made may live until the very end.
struct Loaded {
    QLibrary* lib = nullptr;
    Library info;
};

/// Loads library id from the first of candidates that loads and passes check (which fills version or error).
/// A plain name lets the system search for it. Returns the library and its state; when none works, the
/// state's error tells why ("7-Zip was not found (looked for ...)"). Used by both libraries' lib().
Loaded loadFirst(const QString& id, const QStringList& candidates, const std::function<bool(QLibrary&, Library&)>& check)
{
    Loaded out;
    out.info.id = id;
    out.info.name = libraryName(id);
    QStringList tried;
    for (const QString& c : candidates) {
        if (c.isEmpty()) continue;
        const bool bare = !c.contains('/') && !c.contains('\\');   // a plain name: let the system search
        if (!bare && !QFileInfo::exists(c)) { tried << QDir::toNativeSeparators(c); continue; }
        auto* lib = new QLibrary(c);
        if (!lib->load()) {
            if (!bare) out.info.error = lib->errorString();
            else tried << c;
            delete lib;
            continue;
        }
        Library info = out.info;
        if (!check(*lib, info)) {
            out.info.error = info.error;
            lib->unload();
            delete lib;
            continue;
        }
        info.available = true;
        info.error.clear();
        info.path = QDir::toNativeSeparators(lib->fileName());
        out.lib = lib;
        out.info = info;
        return out;
    }
    if (out.info.error.isEmpty())
        out.info.error = QCoreApplication::translate("Archive", "%1 was not found (looked for %2)").arg(out.info.name, tried.join(QStringLiteral(", ")));
    return out;
}

} // namespace
} // namespace Archive

// ======================================================================= 7-Zip

#ifdef DIRMAESTRO_7ZIP

#ifdef _WIN32
#undef WIN32_LEAN_AND_MEAN   // 7-Zip needs the OLE types (PROPVARIANT, BSTR)
#include <windows.h>
#include <ole2.h>
#include <oleauto.h>
#endif

#include "CPP/Common/MyWindows.h"
#include "CPP/Common/MyInitGuid.h"
#include "CPP/Common/MyCom.h"
#include "CPP/7zip/Archive/IArchive.h"
#include "CPP/7zip/ICoder.h"
#include "CPP/7zip/IPassword.h"

namespace Archive {
namespace SevenZip {
namespace {

struct Format {
    GUID clsid;
    QString name;
    QStringList extensions;
};

struct Lib {
    Loaded loaded;
    Func_CreateObject createObject = nullptr;
    QList<Format> formats;
};

QMutex g_libMutex;
Lib* g_lib = nullptr;

/// Frees what a PROPVARIANT holds (PropVariantClear on Windows, VariantClear elsewhere).
void clearProp(PROPVARIANT* v)
{
#ifdef _WIN32
    ::PropVariantClear(v);
#else
    ::VariantClear(v);   // the non-Windows MyWindows.h has PROPVARIANT == VARIANT
#endif
}

/// A BSTR as QString (null: "").
QString fromBstr(BSTR s) { return s ? QString::fromWCharArray(s) : QString(); }

/// s as a new BSTR (the caller frees it, here 7-Zip does).
BSTR toBstr(const QString& s)
{
    const std::wstring w = s.toStdWString();
    return ::SysAllocString(w.c_str());
}

/// Where 7-Zip's library is looked for, in order: the file set in Preferences (then only that), the
/// DIRMAESTRO_7Z_LIBRARY environment variable, next to the program, the installed 7-Zip (registry, Program
/// Files) on Windows, the usual lib folders on Linux and macOS.
QStringList candidates()
{
    const QString custom = overrideFor(QStringLiteral("7zip"));
    if (!custom.isEmpty()) return {custom};
    QStringList out;
    out << qEnvironmentVariable("DIRMAESTRO_7Z_LIBRARY");
    const QString appDir = QCoreApplication::applicationDirPath();
#ifdef _WIN32
    out << appDir + "/7z.dll";
    for (const char* key : {"HKEY_LOCAL_MACHINE\\SOFTWARE\\7-Zip", "HKEY_CURRENT_USER\\SOFTWARE\\7-Zip"}) {
        QSettings reg(QString::fromLatin1(key), QSettings::NativeFormat);
        for (const char* v : {"Path64", "Path"})
            if (reg.contains(v)) out << QDir::fromNativeSeparators(reg.value(v).toString()) + "/7z.dll";
    }
    out << QDir::fromNativeSeparators(qEnvironmentVariable("ProgramFiles")) + "/7-Zip/7z.dll"
        << "C:/Program Files/7-Zip/7z.dll";
#else
    out << appDir + "/7z.dylib" << appDir + "/../Frameworks/7z.dylib";
#ifdef Q_OS_MACOS
    out << "/opt/homebrew/lib/lib7z.dylib" << "/opt/homebrew/lib/7z.dylib"
        << "/usr/local/lib/lib7z.dylib" << "/usr/local/lib/7z.dylib";
#else
    out << appDir + "/7z.so" << "/usr/lib/7zip/7z.so" << "/usr/lib64/7zip/7z.so" << "/usr/libexec/7zip/7z.so"
        << "/usr/local/lib/7zip/7z.so" << "/opt/7zip/7z.so" << "/usr/lib/x86_64-linux-gnu/7zip/7z.so";
#endif
#endif
    return out;
}

/// The 7-Zip library, loaded on first use (thread-safe); 7-Zip 23 or newer, or p7zip with its older object
/// layout outside Windows. info.available tells whether it could be loaded.
Lib* lib()
{
    QMutexLocker l(&g_libMutex);
    if (g_lib) return g_lib;
    auto* lb = new Lib;
    lb->loaded = loadFirst(QStringLiteral("7zip"), candidates(), [lb](QLibrary& q, Library& info) {
        auto getModuleProp = reinterpret_cast<Func_GetModuleProp>(q.resolve("GetModuleProp"));
        UInt32 interfaceType = NModuleInterfaceType::k_IUnknown_VirtDestructor_No;
#ifndef _WIN32
        if (!getModuleProp) {   // p7zip and 7-Zip before 23 use another object layout
            info.error = QCoreApplication::translate("Archive", "%1 is too old (7-Zip 23 or newer is needed)").arg(q.fileName());
            return false;
        }
#endif
        if (getModuleProp) {
            PROPVARIANT v;
            v.vt = VT_EMPTY;
            if (getModuleProp(NModulePropID::kInterfaceType, &v) == S_OK && v.vt == VT_UI4) interfaceType = v.ulVal;
            clearProp(&v);
            if (getModuleProp(NModulePropID::kVersion, &v) == S_OK && v.vt == VT_UI4)
                info.version = QStringLiteral("%1.%2").arg(v.ulVal >> 16).arg(v.ulVal & 0xFFFF, 2, 10, QLatin1Char('0'));
            clearProp(&v);
        }
        if (interfaceType != NModuleInterfaceType::k_IUnknown_VirtDestructor_ThisModule) {
            info.error = QCoreApplication::translate("Archive", "%1 was built with another interface type").arg(q.fileName());
            return false;
        }
        lb->createObject = reinterpret_cast<Func_CreateObject>(q.resolve("CreateObject"));
        auto numFormats = reinterpret_cast<Func_GetNumberOfFormats>(q.resolve("GetNumberOfFormats"));
        auto handlerProp = reinterpret_cast<Func_GetHandlerProperty2>(q.resolve("GetHandlerProperty2"));
        if (!lb->createObject || !numFormats || !handlerProp) {
            info.error = QCoreApplication::translate("Archive", "%1 is not a 7-Zip library").arg(q.fileName());
            return false;
        }
        UInt32 n = 0;
        numFormats(&n);
        lb->formats.clear();
        for (UInt32 i = 0; i < n; ++i) {
            Format f;
            PROPVARIANT v;
            v.vt = VT_EMPTY;
            if (handlerProp(i, NArchive::NHandlerPropID::kClassID, &v) != S_OK || v.vt != VT_BSTR
                || ::SysStringByteLen(v.bstrVal) != sizeof(GUID)) { clearProp(&v); continue; }
            memcpy(&f.clsid, v.bstrVal, sizeof(GUID));
            clearProp(&v);
            if (handlerProp(i, NArchive::NHandlerPropID::kName, &v) == S_OK && v.vt == VT_BSTR) f.name = fromBstr(v.bstrVal);
            clearProp(&v);
            if (handlerProp(i, NArchive::NHandlerPropID::kExtension, &v) == S_OK && v.vt == VT_BSTR)
                f.extensions = fromBstr(v.bstrVal).toLower().split(' ', Qt::SkipEmptyParts);
            clearProp(&v);
            lb->formats << f;
        }
        return true;
    });
    g_lib = lb;
    return g_lib;
}

// ---------------------------------------------------------------- COM objects

class InFile Z7_final : public IInStream, public CMyUnknownImp
{
    Z7_IFACES_IMP_UNK_2(ISequentialInStream, IInStream)
public:
    QFile file;
};

Z7_COM7F_IMF(InFile::Read(void* data, UInt32 size, UInt32* processed))
{
    const qint64 n = file.read(static_cast<char*>(data), size);
    if (processed) *processed = n < 0 ? 0 : UInt32(n);
    return n < 0 ? E_FAIL : S_OK;
}

Z7_COM7F_IMF(InFile::Seek(Int64 offset, UInt32 origin, UInt64* newPos))
{
    qint64 base = 0;
    if (origin == 1) base = file.pos();
    else if (origin == 2) base = file.size();
    else if (origin != 0) return STG_E_INVALIDFUNCTION;
    const qint64 to = base + offset;
    if (to < 0) return HRESULT_WIN32_ERROR_NEGATIVE_SEEK;
    if (!file.seek(to)) return E_FAIL;
    if (newPos) *newPos = UInt64(to);
    return S_OK;
}

/// Answers 7-Zip's password question with askPassword: E_ABORT when cancelled; *asked tells a password was given.
HRESULT passwordFor(const QString& archive, BSTR* password, bool* asked)
{
    const auto pw = askPassword(archive);
    if (!pw) return E_ABORT;
    if (asked) *asked = true;
    *password = toBstr(*pw);
    return *password ? S_OK : E_OUTOFMEMORY;
}

class OpenCallback Z7_final : public IArchiveOpenCallback, public ICryptoGetTextPassword, public CMyUnknownImp
{
    Z7_IFACES_IMP_UNK_2(IArchiveOpenCallback, ICryptoGetTextPassword)
public:
    QString archive;
    bool passwordAsked = false;
};

Z7_COM7F_IMF(OpenCallback::SetTotal(const UInt64*, const UInt64*)) { return S_OK; }
Z7_COM7F_IMF(OpenCallback::SetCompleted(const UInt64*, const UInt64*)) { return S_OK; }
Z7_COM7F_IMF(OpenCallback::CryptoGetTextPassword(BSTR* password)) { return passwordFor(archive, password, &passwordAsked); }

class OutFile Z7_final : public ISequentialOutStream, public CMyUnknownImp
{
    Z7_COM_UNKNOWN_IMP_0
    Z7_IFACE_COM7_IMP(ISequentialOutStream)
public:
    QFile file;
    std::function<bool(qint64)> progress;
    bool cancelled = false;
};

Z7_COM7F_IMF(OutFile::Write(const void* data, UInt32 size, UInt32* processed))
{
    const qint64 n = file.write(static_cast<const char*>(data), size);
    if (processed) *processed = n < 0 ? 0 : UInt32(n);
    if (n != qint64(size)) return E_FAIL;
    if (progress && !progress(n)) { cancelled = true; return E_ABORT; }
    return S_OK;
}

/// Property id of item i of an open 7-Zip archive as text ("" when it has none). Example: propString(arc, i, kpidPath)
QString propString(IInArchive* a, UInt32 i, PROPID id)
{
    PROPVARIANT v;
    v.vt = VT_EMPTY;
    QString s;
    if (a->GetProperty(i, id, &v) == S_OK && v.vt == VT_BSTR) s = fromBstr(v.bstrVal);
    clearProp(&v);
    return s;
}

/// Property id of item i as a flag (false when it has none). Example: propBool(arc, i, kpidIsDir)
bool propBool(IInArchive* a, UInt32 i, PROPID id)
{
    PROPVARIANT v;
    v.vt = VT_EMPTY;
    bool b = false;
    if (a->GetProperty(i, id, &v) == S_OK && v.vt == VT_BOOL) b = v.boolVal != VARIANT_FALSE;
    clearProp(&v);
    return b;
}

/// Property id of item i as a number; *has tells whether it has one. Example: propNumber(arc, i, kpidSize)
quint64 propNumber(IInArchive* a, UInt32 i, PROPID id, bool* has = nullptr)
{
    PROPVARIANT v;
    v.vt = VT_EMPTY;
    quint64 n = 0;
    bool ok = true;
    if (a->GetProperty(i, id, &v) == S_OK) {
        switch (v.vt) {
        case VT_UI8: n = v.uhVal.QuadPart; break;
        case VT_UI4: n = v.ulVal; break;
        case VT_UI2: n = v.uiVal; break;
        case VT_UI1: n = v.bVal; break;
        default: ok = false;
        }
    } else {
        ok = false;
    }
    clearProp(&v);
    if (has) *has = ok;
    return n;
}

/// Property id of item i as a date and time (invalid when it has none). Example: propTime(arc, i, kpidMTime)
QDateTime propTime(IInArchive* a, UInt32 i, PROPID id)
{
    PROPVARIANT v;
    v.vt = VT_EMPTY;
    QDateTime t;
    if (a->GetProperty(i, id, &v) == S_OK && v.vt == VT_FILETIME)
        t = fromFileTime((quint64(v.filetime.dwHighDateTime) << 32) | v.filetime.dwLowDateTime);
    clearProp(&v);
    return t;
}

/// Opens `file` with the handler that accepts it; formats whose extension fits are tried first.
CMyComPtr<IInArchive> openArchive(const QString& file, const QString& passwordKey, QString* formatName, QString* err)
{
    Lib* l = lib();
    if (!l->loaded.info.available) { *err = l->loaded.info.error; return nullptr; }
    auto* stream = new InFile;
    CMyComPtr<IInStream> streamRef(stream);
    stream->file.setFileName(file);
    if (!stream->file.open(QIODevice::ReadOnly)) { *err = stream->file.errorString(); return nullptr; }
    const QString ext = QFileInfo(file).suffix().toLower();
    QList<const Format*> order;
    for (const Format& f : l->formats) if (f.extensions.contains(ext)) order << &f;
    for (const Format& f : l->formats) if (!f.extensions.contains(ext)) order << &f;
    bool wrongPassword = false;
    for (const Format* f : std::as_const(order)) {
        CMyComPtr<IInArchive> arc;
        if (l->createObject(&f->clsid, &IID_IInArchive, reinterpret_cast<void**>(&arc)) != S_OK || !arc) continue;
        stream->file.seek(0);
        auto* cb = new OpenCallback;
        CMyComPtr<IArchiveOpenCallback> cbRef(cb);
        cb->archive = passwordKey;
        const UInt64 maxStart = 1 << 23;
        const HRESULT hr = arc->Open(streamRef, &maxStart, cbRef);
        if (hr == S_OK) {
            if (formatName) *formatName = f->name;
            return arc;
        }
        arc->Close();
        if (hr == E_ABORT) { *err = QCoreApplication::translate("Archive", "Cancelled"); return nullptr; }
        if (cb->passwordAsked) {   // encrypted names: the format was right, the password was not
            wrongPassword = true;
            forgetPassword(passwordKey);
            break;
        }
    }
    *err = wrongPassword ? QCoreApplication::translate("Archive", "Wrong password for %1").arg(QFileInfo(passwordKey).fileName())
                         : QCoreApplication::translate("Archive", "%1 is not an archive 7-Zip can read").arg(QFileInfo(file).fileName());
    return nullptr;
}

class ExtractCallback Z7_final : public IArchiveExtractCallback, public ICryptoGetTextPassword, public CMyUnknownImp
{
    Z7_IFACES_IMP_UNK_2(IArchiveExtractCallback, ICryptoGetTextPassword)
    Z7_IFACE_COM7_IMP(IProgress)
public:
    IInArchive* arc = nullptr;
    QString archive;
    QHash<int, QString> targets;
    std::function<bool(qint64)> progress;
    QStringList errors;
    bool cancelled = false;
    bool passwordAsked = false;
    void dropPartial()   // after a cancel, 7-Zip does not report the file it was writing
    {
        if (!m_out) return;
        m_out->file.close();
        QFile::remove(m_target);
        m_outRef.Release();
        m_out = nullptr;
    }
private:
    OutFile* m_out = nullptr;
    CMyComPtr<ISequentialOutStream> m_outRef;
    UInt32 m_index = 0;
    QString m_target;
};

Z7_COM7F_IMF(ExtractCallback::SetTotal(UInt64)) { return S_OK; }
Z7_COM7F_IMF(ExtractCallback::SetCompleted(const UInt64*)) { return cancelled ? E_ABORT : S_OK; }
Z7_COM7F_IMF(ExtractCallback::CryptoGetTextPassword(BSTR* password))
{
    const HRESULT hr = passwordFor(archive, password, &passwordAsked);
    if (hr == E_ABORT) cancelled = true;
    return hr;
}

Z7_COM7F_IMF(ExtractCallback::GetStream(UInt32 index, ISequentialOutStream** outStream, Int32 askMode))
{
    *outStream = nullptr;
    m_out = nullptr;
    m_outRef.Release();
    m_index = index;
    m_target = targets.value(int(index));
    if (askMode != NArchive::NExtract::NAskMode::kExtract || m_target.isEmpty()) return S_OK;
    if (propBool(arc, index, kpidIsDir)) {
        QDir().mkpath(m_target);
        return S_OK;
    }
    QDir().mkpath(QFileInfo(m_target).absolutePath());
    m_out = new OutFile;
    m_outRef = m_out;
    m_out->file.setFileName(m_target);
    m_out->progress = progress;
    if (!m_out->file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        errors << QDir::toNativeSeparators(m_target) + QStringLiteral(": ") + m_out->file.errorString();
        m_outRef.Release();
        m_out = nullptr;
        return S_OK;   // skip this one, go on with the rest
    }
    *outStream = m_outRef;
    m_outRef->AddRef();
    return S_OK;
}

Z7_COM7F_IMF(ExtractCallback::PrepareOperation(Int32)) { return S_OK; }

Z7_COM7F_IMF(ExtractCallback::SetOperationResult(Int32 result))
{
    using namespace NArchive::NExtract::NOperationResult;
    const QString name = propString(arc, m_index, kpidPath);
    if (m_out) {
        if (m_out->cancelled) cancelled = true;
        m_out->file.close();
        if (result != kOK || cancelled) {
            QFile::remove(m_target);   // never leave half a file
        } else {
            const QDateTime t = propTime(arc, m_index, kpidMTime);
            QFile f(m_target);
            if (t.isValid() && f.open(QIODevice::Append)) f.setFileTime(t, QFileDevice::FileModificationTime);
        }
    }
    if (result != kOK && !cancelled) {
        QString why;
        switch (result) {
        case kUnsupportedMethod: why = QCoreApplication::translate("Archive", "unsupported compression method"); break;
        case kCRCError:          why = passwordAsked ? QCoreApplication::translate("Archive", "wrong password") : QCoreApplication::translate("Archive", "CRC error (damaged)"); break;
        case kDataError:         why = passwordAsked ? QCoreApplication::translate("Archive", "wrong password") : QCoreApplication::translate("Archive", "data error (damaged)"); break;
        case kWrongPassword:     why = QCoreApplication::translate("Archive", "wrong password"); break;
        case kUnexpectedEnd:     why = QCoreApplication::translate("Archive", "unexpected end of archive"); break;
        default:                 why = QCoreApplication::translate("Archive", "error %1").arg(result); break;
        }
        errors << name + QStringLiteral(": ") + why;
        if (passwordAsked) forgetPassword(archive);
    }
    m_outRef.Release();
    m_out = nullptr;
    return S_OK;
}

/// The 7-Zip formats that only wrap one other file (gzip, xz, zstd, ...): a .tar.gz shows the tar inside.
const QSet<QString>& wrappers()
{
    static const QSet<QString> w{"gzip", "bzip2", "xz", "zstd", "lzma", "lzma86", "z", "lz", "lz4", "lizard", "brotli"};
    return w;
}

/// The cache file the inner .tar of a wrapped archive is unpacked to, named by the archive's path, size and
/// date (so a changed archive gets a new one). Cache files older than a day are removed on the way.
QString cacheFileFor(const QString& archive, const QFileInfo& fi)
{
    const QByteArray key = (archive + '|' + QString::number(fi.size()) + '|' + QString::number(fi.lastModified().toMSecsSinceEpoch())).toUtf8();
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/archives");
    QDir().mkpath(dir);
    // left behind by an earlier run: gone after a day
    const QDateTime dayAgo = QDateTime::currentDateTime().addDays(-1);
    for (const QFileInfo& old : QDir(dir).entryInfoList({QStringLiteral("*.tar"), QStringLiteral("*.part")}, QDir::Files))
        if (old.lastModified() < dayAgo) QFile::remove(old.absoluteFilePath());
    return dir + '/' + QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha1).toHex()) + QStringLiteral(".tar");
}

} // namespace

/// 7-Zip's state: loaded or not, version, path, why not.
Library info() { return lib()->loaded.info; }

/// Forgets the loaded 7-Zip (its path changed): the next use loads it again; the old one stays in memory.
void reset()
{
    QMutexLocker l(&g_libMutex);
    g_lib = nullptr;   // the old one stays loaded: objects it made may still be in use
}

/// Reads the item list of archive with 7-Zip into idx; a .tar.gz (and the like) is unpacked once into the
/// cache and its tar is listed instead. False and *err when it can't be opened (password cancelled, damaged).
bool build(const QString& archive, Index& idx, QString* err)
{
    const QFileInfo fi(archive);
    QString format;
    CMyComPtr<IInArchive> arc = openArchive(archive, archive, &format, err);
    if (!arc) return false;
    UInt32 n = 0;
    arc->GetNumberOfItems(&n);

    // .tar.gz and friends: show the tar inside (unpacked once into the cache folder)
    if (n == 1 && wrappers().contains(format.toLower())) {
        const QString inner = propString(arc, 0, kpidPath);
        const QString lower = fi.fileName().toLower();
        if (inner.toLower().endsWith(QLatin1String(".tar")) || lower.endsWith(QLatin1String(".tgz")) || lower.endsWith(QLatin1String(".tbz"))
            || lower.endsWith(QLatin1String(".tbz2")) || lower.endsWith(QLatin1String(".txz")) || lower.endsWith(QLatin1String(".tzst"))) {
            const QString tarFile = cacheFileFor(archive, fi);
            if (!QFileInfo::exists(tarFile)) {
                auto* cb = new ExtractCallback;
                CMyComPtr<IArchiveExtractCallback> cbRef(cb);
                cb->arc = arc;
                cb->archive = archive;
                cb->targets.insert(0, tarFile + QStringLiteral(".part"));
                const UInt32 index = 0;
                arc->Extract(&index, 1, 0, cbRef);
                if (!cb->errors.isEmpty() || !QFile::rename(tarFile + QStringLiteral(".part"), tarFile))
                    QFile::remove(tarFile + QStringLiteral(".part"));
            }
            QString innerFormat, innerErr;
            if (QFileInfo::exists(tarFile)) {
                if (CMyComPtr<IInArchive> tar = openArchive(tarFile, archive, &innerFormat, &innerErr)) {
                    arc->Close();
                    arc = tar;
                    idx.openPath = tarFile;
                    arc->GetNumberOfItems(&n);
                }
            }
        }
    }

    const QString fallbackName = fi.completeBaseName();
    for (UInt32 i = 0; i < n; ++i) {
        QString path = propString(arc, i, kpidPath);
        if (path.isEmpty()) path = fallbackName;
        if (propBool(arc, i, kpidIsAnti)) continue;
        Node node;
        node.index = int(i);
        node.isDir = propBool(arc, i, kpidIsDir);
        node.size = node.isDir ? 0 : qint64(propNumber(arc, i, kpidSize));
        node.modified = propTime(arc, i, kpidMTime);
        bool hasPosix = false;
        const quint64 posix = propNumber(arc, i, kpidPosixAttrib, &hasPosix);
        if (hasPosix) {
            node.perms = uint(posix & 07777);
        } else {
            const quint64 attrib = propNumber(arc, i, kpidAttrib);
            node.perms = (attrib & 0x8000) ? uint((attrib >> 16) & 07777) : (node.isDir ? 0755u : 0644u);
        }
        addNode(idx, path, node);
    }
    arc->Close();
    return true;
}

/// Writes the items of targets (item number -> target file) with 7-Zip; progress gets the bytes written and
/// returning false cancels. Returns the errors (empty = all fine); a half-written file is removed.
QStringList extract(const Index& idx, const QString& archive, const QHash<int, QString>& targets,
                    const std::function<bool(qint64)>& progress)
{
    QString err;
    CMyComPtr<IInArchive> arc = openArchive(idx.openPath, archive, nullptr, &err);
    if (!arc) return {err};
    std::vector<UInt32> indices;
    for (auto it = targets.constBegin(); it != targets.constEnd(); ++it) if (it.key() >= 0) indices.push_back(UInt32(it.key()));
    std::sort(indices.begin(), indices.end());   // 7-Zip wants them in order
    auto* cb = new ExtractCallback;
    CMyComPtr<IArchiveExtractCallback> cbRef(cb);
    cb->arc = arc;
    cb->archive = archive;
    cb->targets = targets;
    cb->progress = progress;
    const HRESULT hr = arc->Extract(indices.data(), UInt32(indices.size()), 0, cbRef);
    cb->dropPartial();
    arc->Close();
    QStringList errors = cb->errors;
    if (cb->cancelled || hr == E_ABORT) errors << QCoreApplication::translate("Archive", "cancelled");
    else if (hr != S_OK && errors.isEmpty())
        errors << QCoreApplication::translate("Archive", "%1: extracting failed (0x%2)").arg(QFileInfo(archive).fileName()).arg(quint32(hr), 8, 16, QLatin1Char('0'));
    return errors;
}

} // namespace SevenZip
} // namespace Archive

#else // built without the 7-Zip headers

namespace Archive {
namespace SevenZip {
/// Built without the 7-Zip headers: 7-Zip is reported as not available (build, extract fail with that reason).
Library info()
{
    Library l;
    l.id = QStringLiteral("7zip");
    l.name = libraryName(l.id);
    l.error = QCoreApplication::translate("Archive", "Directory Maestro was built without the 7-Zip headers (see DIRMAESTRO_7ZIP_SOURCE in CMakeLists.txt).");
    return l;
}
void reset() {}
bool build(const QString&, Index&, QString* err) { *err = info().error; return false; }
QStringList extract(const Index&, const QString&, const QHash<int, QString>&, const std::function<bool(qint64)>&) { return {info().error}; }
} // namespace SevenZip
} // namespace Archive

#endif

// ======================================================================= UnRAR
// RARLAB's UnRAR library: UnRAR64.dll / UnRAR.dll on Windows, libunrar.so elsewhere. Its C interface
// is declared here (as in the SDK's dll.hpp), so no SDK is needed to build.

namespace Archive {
namespace UnRar {
namespace {

#if defined(_WIN32) && !defined(_WIN64)
#define QL_RARAPI __stdcall
#else
#define QL_RARAPI
#endif

enum {
    ERAR_SUCCESS = 0, ERAR_END_ARCHIVE = 10, ERAR_NO_MEMORY, ERAR_BAD_DATA, ERAR_BAD_ARCHIVE, ERAR_UNKNOWN_FORMAT,
    ERAR_EOPEN, ERAR_ECREATE, ERAR_ECLOSE, ERAR_EREAD, ERAR_EWRITE, ERAR_SMALL_BUF, ERAR_UNKNOWN,
    ERAR_MISSING_PASSWORD, ERAR_EREFERENCE, ERAR_BAD_PASSWORD, ERAR_LARGE_DICT
};
enum { RAR_OM_LIST = 0, RAR_OM_EXTRACT = 1 };
enum { RAR_SKIP = 0, RAR_TEST = 1, RAR_EXTRACT = 2 };
enum { RAR_VOL_ASK = 0, RAR_VOL_NOTIFY = 1 };
enum { UCM_CHANGEVOLUME, UCM_PROCESSDATA, UCM_NEEDPASSWORD, UCM_CHANGEVOLUMEW, UCM_NEEDPASSWORDW, UCM_LARGEDICT };
enum { RHDF_ENCRYPTED = 0x04, RHDF_DIRECTORY = 0x20 };
enum { HOST_UNIX = 3 };

using RarCallback = int(QL_RARAPI*)(unsigned msg, intptr_t userData, intptr_t p1, intptr_t p2);

#pragma pack(push, 1)
struct HeaderDataEx {
    char ArcName[1024];
    wchar_t ArcNameW[1024];
    char FileName[1024];
    wchar_t FileNameW[1024];
    unsigned Flags;
    unsigned PackSize;
    unsigned PackSizeHigh;
    unsigned UnpSize;
    unsigned UnpSizeHigh;
    unsigned HostOS;
    unsigned FileCRC;
    unsigned FileTime;
    unsigned UnpVer;
    unsigned Method;
    unsigned FileAttr;
    char* CmtBuf;
    unsigned CmtBufSize;
    unsigned CmtSize;
    unsigned CmtState;
    unsigned DictSize;
    unsigned HashType;
    char Hash[32];
    unsigned RedirType;
    wchar_t* RedirName;
    unsigned RedirNameSize;
    unsigned DirTarget;
    unsigned MtimeLow;
    unsigned MtimeHigh;
    unsigned CtimeLow;
    unsigned CtimeHigh;
    unsigned AtimeLow;
    unsigned AtimeHigh;
    wchar_t* ArcNameEx;
    unsigned ArcNameExSize;
    wchar_t* FileNameEx;
    unsigned FileNameExSize;
    unsigned Reserved[982];
};

struct OpenArchiveDataEx {
    char* ArcName;
    wchar_t* ArcNameW;
    unsigned OpenMode;
    unsigned OpenResult;
    char* CmtBuf;
    unsigned CmtBufSize;
    unsigned CmtSize;
    unsigned CmtState;
    unsigned Flags;
    RarCallback Callback;
    intptr_t UserData;
    unsigned OpFlags;
    wchar_t* CmtBufW;
    unsigned Reserved[25];
};
#pragma pack(pop)

using Fn_Open = void*(QL_RARAPI*)(OpenArchiveDataEx*);
using Fn_Close = int(QL_RARAPI*)(void*);
using Fn_ReadHeader = int(QL_RARAPI*)(void*, HeaderDataEx*);
using Fn_ProcessW = int(QL_RARAPI*)(void*, int, wchar_t*, wchar_t*);
using Fn_DllVersion = int(QL_RARAPI*)();

struct Lib {
    Loaded loaded;
    Fn_Open open = nullptr;
    Fn_Close close = nullptr;
    Fn_ReadHeader readHeader = nullptr;
    Fn_ProcessW process = nullptr;
};

QMutex g_libMutex;
Lib* g_lib = nullptr;

/// Where the UnRAR library is looked for, in order: the file set in Preferences (then only that), the
/// DIRMAESTRO_UNRAR_LIBRARY environment variable, next to the program, Program Files/UnrarDLL on Windows,
/// libunrar in the usual lib folders elsewhere, last the plain name (the system's search path).
QStringList candidates()
{
    const QString custom = overrideFor(QStringLiteral("unrar"));
    if (!custom.isEmpty()) return {custom};
    QStringList out;
    out << qEnvironmentVariable("DIRMAESTRO_UNRAR_LIBRARY");
    const QString appDir = QCoreApplication::applicationDirPath();
#ifdef _WIN32
#ifdef _WIN64
    const QStringList names{"UnRAR64.dll"};
    const QString sub = QStringLiteral("/x64/");
#else
    const QStringList names{"UnRAR.dll"};
    const QString sub = QStringLiteral("/");
#endif
    for (const QString& n : names) {
        out << appDir + '/' + n;
        for (const QString& base : {qEnvironmentVariable("ProgramFiles"), qEnvironmentVariable("ProgramFiles(x86)")})
            if (!base.isEmpty()) out << QDir::fromNativeSeparators(base) + "/UnrarDLL" + sub + n;
    }
    out << names;   // on the DLL search path
#else
#ifdef Q_OS_MACOS
    out << appDir + "/libunrar.dylib" << appDir + "/../Frameworks/libunrar.dylib"
        << "/opt/homebrew/lib/libunrar.dylib" << "/usr/local/lib/libunrar.dylib"
        << "libunrar.dylib";
#else
    out << appDir + "/libunrar.so" << "/usr/lib/x86_64-linux-gnu/libunrar.so.5" << "/usr/lib/x86_64-linux-gnu/libunrar.so"
        << "/usr/lib64/libunrar.so" << "/usr/lib/libunrar.so" << "/usr/local/lib/libunrar.so"
        << "libunrar.so.5" << "libunrar.so";
#endif
#endif
    return out;
}

/// The UnRAR library, loaded on first use (thread-safe), with its functions resolved; info.available tells
/// whether it could be loaded.
Lib* lib()
{
    QMutexLocker l(&g_libMutex);
    if (g_lib) return g_lib;
    auto* lb = new Lib;
    lb->loaded = loadFirst(QStringLiteral("unrar"), candidates(), [lb](QLibrary& q, Library& info) {
        lb->open = reinterpret_cast<Fn_Open>(q.resolve("RAROpenArchiveEx"));
        lb->close = reinterpret_cast<Fn_Close>(q.resolve("RARCloseArchive"));
        lb->readHeader = reinterpret_cast<Fn_ReadHeader>(q.resolve("RARReadHeaderEx"));
        lb->process = reinterpret_cast<Fn_ProcessW>(q.resolve("RARProcessFileW"));
        auto version = reinterpret_cast<Fn_DllVersion>(q.resolve("RARGetDllVersion"));
        if (!lb->open || !lb->close || !lb->readHeader || !lb->process || !version) {
            info.error = QCoreApplication::translate("Archive", "%1 is not an UnRAR library").arg(q.fileName());
            return false;
        }
        const int v = version();
        if (v < 8) {   // the 64 bit file times arrived with API version 8 (UnRAR 5)
            info.error = QCoreApplication::translate("Archive", "%1 is too old (UnRAR 5 or newer is needed)").arg(q.fileName());
            return false;
        }
        info.version = QCoreApplication::translate("Archive", "DLL API %1").arg(v);
        return true;
    });
    g_lib = lb;
    return g_lib;
}

/// State the library's callback works with
struct Context {
    QString archive;
    std::function<bool(qint64)> progress;
    bool passwordAsked = false;
    bool cancelled = false;
};

/// UnRAR's callback while listing or extracting: reports progress (returning -1 cancels), answers the password
/// question with askPassword, refuses missing volumes, allows large dictionaries. userData is the Context.
int QL_RARAPI callback(unsigned msg, intptr_t userData, intptr_t p1, intptr_t p2)
{
    auto* c = reinterpret_cast<Context*>(userData);
    switch (msg) {
    case UCM_CHANGEVOLUME:
    case UCM_CHANGEVOLUMEW:
        return p2 == RAR_VOL_ASK ? -1 : 1;   // a missing volume ends it; the next one is fine
    case UCM_PROCESSDATA:
        if (c->progress && !c->progress(qint64(p2))) { c->cancelled = true; return -1; }
        return 1;
    case UCM_NEEDPASSWORDW: {
        const auto pw = askPassword(c->archive);
        if (!pw) { c->cancelled = true; return -1; }
        c->passwordAsked = true;
        auto* buf = reinterpret_cast<wchar_t*>(p1);
        const int size = int(p2);
        if (!buf || size <= 0) return -1;
        const std::wstring w = pw->toStdWString();
        const int n = std::min(int(w.size()), size - 1);
        std::copy(w.begin(), w.begin() + n, buf);
        buf[n] = 0;
        return 1;
    }
    case UCM_NEEDPASSWORD:
        return -1;   // only asked when the wide version above was not answered
    case UCM_LARGEDICT:
        return 1;    // allow archives with a dictionary above the default limit
    default:
        return 0;
    }
}

/// The message for an UnRAR error code (translated); "wrong password" for a data error after a password was given.
QString errorText(int code, const Context& c)
{
    switch (code) {
    case ERAR_NO_MEMORY:        return QCoreApplication::translate("Archive", "not enough memory");
    case ERAR_BAD_DATA:         return c.passwordAsked ? QCoreApplication::translate("Archive", "wrong password") : QCoreApplication::translate("Archive", "data error (damaged)");
    case ERAR_BAD_ARCHIVE:      return QCoreApplication::translate("Archive", "not a RAR archive");
    case ERAR_UNKNOWN_FORMAT:   return QCoreApplication::translate("Archive", "unknown archive format");
    case ERAR_EOPEN:            return c.cancelled ? QCoreApplication::translate("Archive", "cancelled") : QCoreApplication::translate("Archive", "cannot open the archive or a volume");
    case ERAR_ECREATE:          return QCoreApplication::translate("Archive", "cannot create the file");
    case ERAR_ECLOSE:           return QCoreApplication::translate("Archive", "cannot close the file");
    case ERAR_EREAD:            return QCoreApplication::translate("Archive", "read error");
    case ERAR_EWRITE:           return QCoreApplication::translate("Archive", "write error");
    case ERAR_SMALL_BUF:        return QCoreApplication::translate("Archive", "buffer too small");
    case ERAR_MISSING_PASSWORD: return c.cancelled ? QCoreApplication::translate("Archive", "cancelled") : QCoreApplication::translate("Archive", "a password is needed");
    case ERAR_EREFERENCE:       return QCoreApplication::translate("Archive", "a file it refers to is missing");
    case ERAR_BAD_PASSWORD:     return QCoreApplication::translate("Archive", "wrong password");
    case ERAR_LARGE_DICT:       return QCoreApplication::translate("Archive", "dictionary too large");
    default:                    return c.cancelled ? QCoreApplication::translate("Archive", "cancelled") : QCoreApplication::translate("Archive", "error %1").arg(code);
    }
}

/// Whether code means the password was wrong (then it is forgotten, so the next try asks again).
bool isPasswordError(int code, const Context& c)
{
    return code == ERAR_BAD_PASSWORD || (c.passwordAsked && code == ERAR_BAD_DATA);
}

#ifndef _WIN32
/// UnRAR turns wide names into file names with the C library's multibyte functions. When the
/// locale is not UTF-8 (LANG unset, "C"), names like "für.txt" cannot be written, so the
/// calls run with a UTF-8 character set on this thread only.
struct Utf8Locale {
    locale_t loc = nullptr;
    locale_t old = nullptr;
    Utf8Locale()
    {
        const char* cs = nl_langinfo(CODESET);
        if (cs && (strcmp(cs, "UTF-8") == 0 || strcmp(cs, "utf8") == 0)) return;
        loc = newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr);
        if (!loc) loc = newlocale(LC_CTYPE_MASK, "en_US.UTF-8", nullptr);
        if (loc) old = uselocale(loc);
    }
    ~Utf8Locale()
    {
        if (!loc) return;
        uselocale(old);
        freelocale(loc);
    }
};
#else
struct Utf8Locale {};
#endif

struct Handle {
    Utf8Locale utf8;   // for as long as the archive is open
    Lib* lib = nullptr;
    void* h = nullptr;
    ~Handle() { if (h) lib->close(h); }
};

/// Opens archive with UnRAR for listing (RAR_OM_LIST) or extracting (RAR_OM_EXTRACT) into handle, which closes
/// it when it goes. False and *err ("<file>: <reason>") when it can't.
bool open(Handle& handle, const QString& archive, unsigned mode, Context& ctx, QString* err)
{
    Lib* l = lib();
    if (!l->loaded.info.available) { *err = l->loaded.info.error; return false; }
    std::wstring name = QDir::toNativeSeparators(archive).toStdWString();
    OpenArchiveDataEx o;
    std::memset(&o, 0, sizeof o);
    o.ArcNameW = name.data();
    o.OpenMode = mode;
    o.Callback = &callback;
    o.UserData = reinterpret_cast<intptr_t>(&ctx);
    handle.lib = l;
    handle.h = l->open(&o);
    if (!handle.h || o.OpenResult != ERAR_SUCCESS) {
        if (isPasswordError(int(o.OpenResult), ctx)) forgetPassword(archive);
        *err = QFileInfo(archive).fileName() + QStringLiteral(": ") + errorText(int(o.OpenResult), ctx);
        return false;
    }
    return true;
}

/// The item's path from an UnRAR header: the wide name, else the 8-bit one.
QString headerName(const HeaderDataEx& h)
{
    QString s = QString::fromWCharArray(h.FileNameW, int(wcsnlen(h.FileNameW, 1024)));
    if (s.isEmpty()) s = QString::fromLocal8Bit(h.FileName, int(strnlen(h.FileName, 1024)));
    return s;
}

} // namespace

/// UnRAR's state: loaded or not, version, path, why not.
Library info() { return lib()->loaded.info; }

/// Forgets the loaded UnRAR (its path changed): the next use loads it again; the old one stays in memory.
void reset()
{
    QMutexLocker l(&g_libMutex);
    g_lib = nullptr;
}

/// Reads the item list of a RAR archive with UnRAR into idx. False and *err when it can't be read.
bool build(const QString& archive, Index& idx, QString* err)
{
    Context ctx;
    ctx.archive = archive;
    Handle h;
    if (!open(h, archive, RAR_OM_LIST, ctx, err)) return false;
    auto hd = std::make_unique<HeaderDataEx>();
    for (int i = 0;; ++i) {
        std::memset(hd.get(), 0, sizeof(HeaderDataEx));
        const int r = h.lib->readHeader(h.h, hd.get());
        if (r == ERAR_END_ARCHIVE) break;
        if (r != ERAR_SUCCESS) {
            if (isPasswordError(r, ctx)) forgetPassword(archive);
            *err = QFileInfo(archive).fileName() + QStringLiteral(": ") + errorText(r, ctx);
            return false;
        }
        Node node;
        node.index = i;
        node.isDir = hd->Flags & RHDF_DIRECTORY;
        node.size = node.isDir ? 0 : qint64((quint64(hd->UnpSizeHigh) << 32) | hd->UnpSize);
        const quint64 mtime = (quint64(hd->MtimeHigh) << 32) | hd->MtimeLow;
        if (mtime) {
            node.modified = fromFileTime(mtime);
        } else if (hd->FileTime) {   // MS-DOS date and time
            const unsigned t = hd->FileTime;
            node.modified = QDateTime(QDate(int(1980 + (t >> 25)), int((t >> 21) & 15), int((t >> 16) & 31)),
                                      QTime(int((t >> 11) & 31), int((t >> 5) & 63), int((t & 31) * 2)));
        }
        node.perms = hd->HostOS == HOST_UNIX ? (hd->FileAttr & 07777) : (node.isDir ? 0755u : 0644u);
        addNode(idx, headerName(*hd), node);
        const int s = h.lib->process(h.h, RAR_SKIP, nullptr, nullptr);
        if (s != ERAR_SUCCESS) {
            *err = QFileInfo(archive).fileName() + QStringLiteral(": ") + errorText(s, ctx);
            return false;
        }
    }
    return true;
}

/// Writes the items of targets (item number -> target file) with UnRAR, reading the archive once from start
/// to the last item wanted (the others are skipped); progress gets the bytes written and returning false cancels. Returns the errors (empty = all fine).
QStringList extract(const QString& archive, const QHash<int, QString>& targets, const std::function<bool(qint64)>& progress)
{
    Context ctx;
    ctx.archive = archive;
    ctx.progress = progress;
    QString err;
    Handle h;
    if (!open(h, archive, RAR_OM_EXTRACT, ctx, &err)) return {err};
    int last = -1;
    for (auto it = targets.constBegin(); it != targets.constEnd(); ++it) last = std::max(last, it.key());
    QStringList errors;
    auto hd = std::make_unique<HeaderDataEx>();
    for (int i = 0; i <= last; ++i) {
        std::memset(hd.get(), 0, sizeof(HeaderDataEx));
        const int r = h.lib->readHeader(h.h, hd.get());
        if (r == ERAR_END_ARCHIVE) break;
        if (r != ERAR_SUCCESS) {
            errors << QFileInfo(archive).fileName() + QStringLiteral(": ") + errorText(r, ctx);
            if (isPasswordError(r, ctx)) forgetPassword(archive);
            break;
        }
        const QString target = targets.value(i);
        if (target.isEmpty()) {
            const int s = h.lib->process(h.h, RAR_SKIP, nullptr, nullptr);
            if (s != ERAR_SUCCESS) { errors << QFileInfo(archive).fileName() + QStringLiteral(": ") + errorText(s, ctx); break; }
            continue;
        }
        if (hd->Flags & RHDF_DIRECTORY) {
            QDir().mkpath(target);
            h.lib->process(h.h, RAR_SKIP, nullptr, nullptr);
            continue;
        }
        // Written under a plain temporary name, then renamed: UnRAR converts names with the C locale on
        // Linux, which may not hold every character; Qt's rename does.
        const QString dir = QFileInfo(target).absolutePath();
        QDir().mkpath(dir);
        const QString part = dir + QStringLiteral("/.dirmaestro-unrar-%1.part").arg(i);
        std::wstring dest = QDir::toNativeSeparators(part).toStdWString();
        int p = h.lib->process(h.h, RAR_EXTRACT, nullptr, dest.data());
        if (p == ERAR_SUCCESS) {
            QFile::remove(target);
            if (!QFile::rename(part, target)) p = ERAR_ECREATE;
        }
        if (p != ERAR_SUCCESS) {
            QFile::remove(part);   // never leave half a file
            if (ctx.cancelled) break;
            errors << headerName(*hd) + QStringLiteral(": ") + errorText(p, ctx);
            if (isPasswordError(p, ctx)) forgetPassword(archive);
            if (p == ERAR_EOPEN || p == ERAR_MISSING_PASSWORD) break;
        }
    }
    if (ctx.cancelled) errors << QCoreApplication::translate("Archive", "cancelled");
    return errors;
}

} // namespace UnRar
} // namespace Archive

// ======================================================================= the public part

namespace Archive {

/// The ids of all libraries known here: {"7zip", "unrar"}.
QStringList libraryIds() { return {QStringLiteral("7zip"), QStringLiteral("unrar")}; }

/// The library's name as shown (an unknown id as it is). Example: libraryName("7zip") == "7-Zip"
QString libraryName(const QString& id)
{
    if (id == QLatin1String("7zip")) return QStringLiteral("7-Zip");
    if (id == QLatin1String("unrar")) return QStringLiteral("UnRAR");
    return id;
}

/// The library's state; loads it on first use. Example: if (library("7zip").available) ...
Library library(const QString& id)
{
    if (id == QLatin1String("7zip")) return SevenZip::info();
    if (id == QLatin1String("unrar")) return UnRar::info();
    Library l;
    l.id = id;
    l.name = id;
    l.error = QCoreApplication::translate("Archive", "unknown library \"%1\"").arg(id);
    return l;
}

/// Whether any library can be used (else archives open in their default application).
bool available()
{
    for (const QString& id : libraryIds()) if (library(id).available) return true;
    return false;
}

/// The file to load a library from (Preferences > Archives); "" = search the usual places.
/// Changing it reloads the library on the next use. Example: setLibraryPath("7zip", "C:/Program Files/7-Zip/7z.dll")
void setLibraryPath(const QString& id, const QString& path)
{
    {
        QMutexLocker l(&g_cfgMutex);
        if (g_libOverride.value(id) == path) return;
        g_libOverride.insert(id, path);
    }
    if (id == QLatin1String("7zip")) SevenZip::reset();
    else if (id == QLatin1String("unrar")) UnRar::reset();
    clearCache();
}

/// The file set by setLibraryPath ("" = none set).
QString libraryPathOverride(const QString& id) { return overrideFor(id); }

/// The shipped mapping: rar and cbr -> "unrar", the other archive types (7z, zip, tar, iso, ...) -> "7zip".
QMap<QString, QString> defaultHandlers()
{
    QMap<QString, QString> m;
    for (const char* e : {"7z", "zip", "zipx", "tar", "tgz", "tbz", "tbz2", "txz", "tzst", "gz", "bz2", "xz", "zst", "lzma",
                          "z", "cab", "iso", "arj", "lzh", "lha", "cpio", "rpm", "deb", "wim", "jar", "apk", "001"})
        m.insert(QString::fromLatin1(e), QStringLiteral("7zip"));
    m.insert(QStringLiteral("rar"), QStringLiteral("unrar"));   // RARLAB's own reader; 7-Zip when it is missing
    m.insert(QStringLiteral("cbr"), QStringLiteral("unrar"));
    return m;
}

/// Sets the mapping (Preferences > Archives). Extensions are tidied ("*.ZIP", ".zip" -> "zip"); entries
/// naming no known library are dropped. Example: setHandlers({{"zip", "7zip"}, {"rar", "unrar"}})
void setHandlers(const QMap<QString, QString>& handlers)
{
    QMap<QString, QString> clean;
    for (auto it = handlers.constBegin(); it != handlers.constEnd(); ++it) {
        QString e = it.key().trimmed().toLower();
        if (e.startsWith(QLatin1String("*."))) e.remove(0, 2);
        if (e.startsWith('.')) e.remove(0, 1);
        if (!e.isEmpty() && libraryIds().contains(it.value())) clean.insert(e, it.value());
    }
    {
        QMutexLocker l(&g_cfgMutex);
        if (g_handlersSet && g_handlers == clean) return;
        g_handlers = clean;
        g_handlersSet = true;
    }
    clearCache();   // another library may read them now
}

/// The mapping in use (the default one until setHandlers is called).
QMap<QString, QString> handlers()
{
    QMutexLocker l(&g_cfgMutex);
    return g_handlersSet ? g_handlers : defaultHandlers();
}

/// The library that reads this file, by its extension; "unrar" falls back to "7zip" when missing.
/// "" = not an archive here (or no library). Example: handlerFor("C:/a/b.zip") == "7zip"
QString handlerFor(const QString& archivePath)
{
    const QString name = Vfs::fileName(archivePath).toLower();
    const int dot = name.lastIndexOf('.');
    if (dot <= 0) return {};
    QString id;
    {
        QMutexLocker l(&g_cfgMutex);
        id = (g_handlersSet ? g_handlers : defaultHandlers()).value(name.mid(dot + 1));
    }
    if (id.isEmpty()) return {};
    if (library(id).available) return id;
    // UnRAR missing: 7-Zip reads RAR too. (Not the other way round: UnRAR reads nothing else.)
    if (id == QLatin1String("unrar") && library(QStringLiteral("7zip")).available) return QStringLiteral("7zip");
    return {};
}

/// Whether the file can be entered like a folder (a library reads it). Example: isBrowsable("C:/a/b.zip")
bool isBrowsable(const QString& filePath) { return !handlerFor(filePath).isEmpty(); }

/// Splits path = archive file [+ "/" + folder inside] into its two parts (either pointer may be null).
/// False for ordinary paths, sftp:// URLs, and when no library reads the file. Checks the disk, but only when
/// a part of the path has an archive's extension (isBrowsable): ordinary paths, also ones that are gone, are
/// answered from the name alone (Vfs::isVirtual asks this for every path; 4000 deleted files cost 0.6 s).
/// Example: split("C:/a/b.zip/docs", &a, &i) -> a == "C:/a/b.zip", i == "docs"
bool split(const QString& path, QString* archive, QString* inner)
{
    if (path.isEmpty() || Remote::isRemote(path)) return false;
    QString p = QDir::cleanPath(QDir::fromNativeSeparators(path));
    bool named = false;   // the archive file found below is one of these parts
    for (const QString& part : p.split(u'/', Qt::SkipEmptyParts))
        if (isBrowsable(part)) { named = true; break; }
    if (!named) return false;
    QString rest;
    // Walk up until something exists: that must be an archive file for this to be "inside".
    for (int guard = 0; guard < 256; ++guard) {
        const QFileInfo fi(p);
        if (fi.exists()) {
            if (fi.isDir() || !isBrowsable(p)) return false;
            if (archive) *archive = fi.absoluteFilePath();
            if (inner) *inner = rest;
            return true;
        }
        const QString parent = Vfs::parentOf(p);
        if (parent.isEmpty() || parent == p) return false;
        rest = rest.isEmpty() ? Vfs::fileName(p) : Vfs::fileName(p) + '/' + rest;
        p = parent;
    }
    return false;
}

/// Whether path is an archive file or inside one. Example: isInside("C:/a/b.zip/docs") is true
bool isInside(const QString& path) { return split(path, nullptr, nullptr); }

namespace {

/// The item list of archive: from the cache while its size, date and library are unchanged, else read by its
/// library (12 archives are kept). nullptr and *err when it is no archive here or can't be read.
/// Used by list and items.
std::shared_ptr<Index> buildIndex(const QString& archive, QString* err)
{
    const QFileInfo fi(archive);
    if (!fi.isFile()) { *err = QCoreApplication::translate("Archive", "%1 not found").arg(QDir::toNativeSeparators(archive)); return nullptr; }
    const QString id = handlerFor(archive);
    if (id.isEmpty()) {
        const QString wanted = handlers().value(fi.suffix().toLower());
        *err = wanted.isEmpty() ? QCoreApplication::translate("Archive", "%1 is not set up as an archive (Preferences > Archives)").arg(fi.fileName())
                                : library(wanted).error;
        return nullptr;
    }
    {
        QMutexLocker l(&g_cacheMutex);
        auto it = g_cache.find(archive);
        if (it != g_cache.end() && (*it)->size == fi.size() && (*it)->mtime == fi.lastModified() && (*it)->library == id) return *it;
    }
    auto idx = std::make_shared<Index>();
    idx->library = id;
    idx->size = fi.size();
    idx->mtime = fi.lastModified();
    idx->openPath = archive;
    const bool ok = id == QLatin1String("unrar") ? UnRar::build(archive, *idx, err) : SevenZip::build(archive, *idx, err);
    if (!ok) return nullptr;
    QMutexLocker l(&g_cacheMutex);
    g_cache.insert(archive, idx);
    g_cacheOrder.removeAll(archive);
    g_cacheOrder.append(archive);
    while (g_cacheOrder.size() > 12) {
        const QString old = g_cacheOrder.takeFirst();
        dropIndex(g_cache.take(old), old);
    }
    return idx;
}

/// An archive item as a row of a folder listing (name, folder or not, size, date, permissions).
Remote::Entry toEntry(const Node& n)
{
    Remote::Entry e;
    e.name = n.name;
    e.isDir = n.isDir;
    e.size = n.size;
    e.modified = n.modified;
    e.perms = n.perms;
    return e;
}

} // namespace

/// The items of one folder inside the archive (innerDir "" = its top). False and *err when the archive
/// can't be read or innerDir is no folder in it. Used to show the folder (RemoteModel), path bar and completion.
/// Example: QList<Remote::Entry> e; QString err; list("C:/a/b.zip", "docs", &e, &err)
bool list(const QString& archive, const QString& innerDir, QList<Remote::Entry>* out, QString* err)
{
    auto idx = buildIndex(archive, err);
    if (!idx) return false;
    QString d = innerDir;
    while (d.endsWith('/')) d.chop(1);
    while (d.startsWith('/')) d.remove(0, 1);
    if (!d.isEmpty() && !idx->dirs.contains(d)) {
        const auto it = idx->all.constFind(d);
        if (it == idx->all.constEnd() || !it->isDir) {
            *err = QCoreApplication::translate("Archive", "\"%1\" is not a folder in %2").arg(d, QFileInfo(archive).fileName());
            return false;
        }
    }
    out->clear();
    for (const Node& n : idx->dirs.value(d)) out->append(toEntry(n));
    return true;
}

/// The item inner and everything below it (inner "" = the whole archive). False and *err when the
/// archive can't be read or inner is not in it. Used for copying out (jobs, dragging), sizes and conflicts.
bool items(const QString& archive, const QString& inner, QList<Item>* out, QString* err)
{
    auto idx = buildIndex(archive, err);
    if (!idx) return false;
    out->clear();
    QString p = inner;
    while (p.endsWith('/')) p.chop(1);
    while (p.startsWith('/')) p.remove(0, 1);
    auto add = [&](const QString& path, const Node& n) { out->append(Item{n.index, path, n.isDir, n.size, n.modified}); };
    if (p.isEmpty()) {   // the whole archive
        for (auto it = idx->all.constBegin(); it != idx->all.constEnd(); ++it) add(it.key(), it.value());
    } else {
        const auto it = idx->all.constFind(p);
        if (it == idx->all.constEnd()) { *err = QCoreApplication::translate("Archive", "\"%1\" not found in %2").arg(p, QFileInfo(archive).fileName()); return false; }
        add(p, *it);
        if (it->isDir) {
            const QString prefix = p + '/';
            for (auto j = idx->all.constBegin(); j != idx->all.constEnd(); ++j)
                if (j.key().startsWith(prefix)) add(j.key(), j.value());
        }
    }
    std::sort(out->begin(), out->end(), [](const Item& a, const Item& b) { return a.path < b.path; });   // folders before their content
    return true;
}

/// Writes the items (index -> target file) and reports the bytes written; progress returning
/// false cancels. Returns the errors (empty = all fine).
QStringList extract(const QString& archive, const QHash<int, QString>& targets, const std::function<bool(qint64)>& progress)
{
    QString err;
    auto idx = buildIndex(archive, &err);
    if (!idx) return {err};
    QHash<int, QString> real;
    for (auto it = targets.constBegin(); it != targets.constEnd(); ++it)
        if (it.key() >= 0) real.insert(it.key(), it.value());
    if (real.isEmpty()) return {};
    return idx->library == QLatin1String("unrar") ? UnRar::extract(archive, real, progress)
                                                   : SevenZip::extract(*idx, archive, real, progress);
}

/// Where items unpacked for other programs go: `<temp>/dirmaestro-archives`, one folder per unpack.
QString tempRoot()
{
    return QDir::tempPath() + QStringLiteral("/dirmaestro-archives");
}

/// Unpacks items inside archives (files, or folders with everything below them) into a new folder under
/// tempRoot(), for programs that need real files: a program run on a selection, a drag to Explorer, a file
/// opened from an archive. Folders there older than a day are removed first. Expects paths inside archives
/// (Archive::isInside); returns the local copies in the same order, "" for one that failed (its message is
/// added to *errors). The new folder goes to *folder. Blocks until done: call it from a worker thread when
/// the items may be large. Two items with the same name (find results) get numbered subfolders.
/// Example: unpack({"C:/a.zip/docs/x.txt"}, &dir, &errors) == {dir + "/x.txt"}
QStringList unpack(const QStringList& paths, QString* folder, QStringList* errors)
{
    const QDateTime limit = QDateTime::currentDateTime().addDays(-1);
    for (const QFileInfo& fi : QDir(tempRoot()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (fi.lastModified() < limit) QDir(fi.absoluteFilePath()).removeRecursively();
    const QString dir = tempRoot() + '/' + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (folder) *folder = dir;
    QStringList out;
    if (!QDir().mkpath(dir)) {
        if (errors) *errors << QCoreApplication::translate("Archive", "Cannot create %1").arg(QDir::toNativeSeparators(dir));
        for (int i = 0; i < paths.size(); ++i) out << QString();
        return out;
    }
    QSet<QString> taken;   // names used in dir
    for (const QString& p : paths) {
        out << QString();
        QString archive, inner, err;
        QList<Item> list;
        if (!split(p, &archive, &inner) || inner.isEmpty()) {
            if (errors) *errors << QCoreApplication::translate("Archive", "Not inside an archive: %1").arg(QDir::toNativeSeparators(p));
            continue;
        }
        if (!items(archive, inner, &list, &err)) { if (errors) *errors << err; continue; }
        while (inner.endsWith('/')) inner.chop(1);
        while (inner.startsWith('/')) inner.remove(0, 1);
        const QString name = Vfs::fileName(p);
        QString top = dir + '/' + name;
        for (int n = 2; taken.contains(top); ++n) top = dir + '/' + QString::number(n) + '/' + name;
        taken.insert(top);
        QHash<int, QString> targets;
        for (const Item& it : std::as_const(list)) {
            const QString target = top + it.path.mid(inner.size());
            if (it.isDir) QDir().mkpath(target);
            else if (it.index >= 0) targets.insert(it.index, target);
        }
        const QStringList failed = targets.isEmpty() ? QStringList() : extract(archive, targets, {});
        if (errors) *errors += failed;
        if (QFileInfo::exists(top)) out.last() = top;
    }
    return out;
}

/// The archive changed on disk: its cached contents are dropped, it is read again next time.
void forget(const QString& archive)
{
    QMutexLocker l(&g_cacheMutex);
    dropIndex(g_cache.take(archive), archive);
    g_cacheOrder.removeAll(archive);
}

/// Forgets the archive passwords typed in (kept in memory only, until Directory Maestro quits).
void forgetPasswords()
{
    QMutexLocker l(&g_pwMutex);
    g_passwords.clear();
}

/// The message shown when something tries to change an archive: "Archives are read-only ...".
QString readOnlyMessage()
{
    return QCoreApplication::translate("Archive", "Archives are read-only in Directory Maestro. Copy the items out of the archive to change them.");
}

} // namespace Archive
