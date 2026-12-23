// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ShellProps.h"

#include <QCoreApplication>
#include <QDir>
#include <QHash>
#include <QMutex>
#include <QPointer>
#include <QRunnable>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QTimeZone>
#include <atomic>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#include <propsys.h>
#include <propvarutil.h>
#include <shlobj.h>
#endif

namespace ShellProps {

namespace {
QList<Prop> g_catalogue;
QHash<QString, int> g_byId;
bool g_built = false;
Options g_options;

struct Val {
    QString text;
    QVariant sort;
};
struct FileVals {
    QDateTime mtime;
    QHash<int, Val> vals;
    QSet<int> requested;   // asked for, not read yet
    bool queued = false;   // a job for this file is queued or running
};
QMutex g_mutex;                   // guards g_cache (the workers write into it)
QHash<QString, FileVals> g_cache; // key(path) ->
std::atomic<int> g_reads{0};
[[maybe_unused]] constexpr int kMaxFiles = 50000;  // the cache starts over beyond this (Windows only)

QString key(const QString& path)
{
#ifdef Q_OS_WIN
    return QDir::cleanPath(QDir::fromNativeSeparators(path)).toLower();
#else
    return QDir::cleanPath(path);
#endif
}

// Reading the properties (Windows: the shell's property handlers) on worker threads
#ifdef Q_OS_WIN
int g_seq = 0;                    // newer requests first
QStringList g_notify;             // GUI thread: files with new values, sent in one batch
bool g_notifyQueued = false;

QThreadPool* pool()
{
    static QThreadPool* p = [] {
        auto* tp = new QThreadPool(QCoreApplication::instance());
        tp->setMaxThreadCount(2);   // handlers read the disk: more threads would not make it faster
        tp->setExpiryTimeout(-1);   // keep the threads (and their COM setup)
        return tp;
    }();
    return p;
}

// GUI thread: collect the files, tell the views at most every 100 ms
void notifyLater(const QString& path)
{
    g_notify << path;
    if (g_notifyQueued) return;
    g_notifyQueued = true;
    QTimer::singleShot(100, notifier(), [] {
        g_notifyQueued = false;
        const QStringList paths = g_notify;
        g_notify.clear();
        emit notifier()->changed(paths);
    });
}

std::vector<PROPERTYKEY> g_keys;   // parallel to g_catalogue

QString fromWide(PCWSTR s) { return s ? QString::fromWCharArray(s) : QString(); }

void buildCatalogue()
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);   // the GUI thread has it already (S_FALSE)
    IPropertyDescriptionList* list = nullptr;
    if (FAILED(PSEnumeratePropertyDescriptions(PDEF_COLUMN, IID_PPV_ARGS(&list))) || !list) return;
    // these are columns of our own already
    static const QSet<QString> own{
        QStringLiteral("System.ItemNameDisplay"), QStringLiteral("System.ItemName"), QStringLiteral("System.FileName"),
        QStringLiteral("System.Size"), QStringLiteral("System.DateModified"), QStringLiteral("System.DateCreated"),
        QStringLiteral("System.DateAccessed"), QStringLiteral("System.ItemTypeText"), QStringLiteral("System.FileAttributes"),
        QStringLiteral("System.ItemFolderPathDisplay"), QStringLiteral("System.ItemPathDisplay"),
        QStringLiteral("System.FileExtension"), QStringLiteral("System.FileOwner"), QStringLiteral("System.ItemType")};
    struct Item { Prop p; PROPERTYKEY k; };
    std::vector<Item> items;
    QSet<QString> seen;
    UINT n = 0;
    list->GetCount(&n);
    for (UINT i = 0; i < n; ++i) {
        IPropertyDescription* d = nullptr;
        if (FAILED(list->GetAt(i, IID_PPV_ARGS(&d))) || !d) continue;
        PWSTR canon = nullptr, disp = nullptr;
        PROPERTYKEY k{};
        if (SUCCEEDED(d->GetCanonicalName(&canon)) && SUCCEEDED(d->GetDisplayName(&disp)) && SUCCEEDED(d->GetPropertyKey(&k))) {
            Prop p;
            p.canonical = fromWide(canon);
            p.title = fromWide(disp).trimmed();
            if (!p.title.isEmpty() && !own.contains(p.canonical) && !seen.contains(p.canonical)) {
                seen.insert(p.canonical);
                p.id = QStringLiteral("prop:") + p.canonical;
                const QStringList parts = p.canonical.split('.');
                p.group = parts.size() >= 3 ? parts.at(1) : QStringLiteral("Other");
                UINT chars = 0;
                if (SUCCEEDED(d->GetDefaultColumnWidth(&chars)) && chars > 0) p.width = qBound(50, int(chars) * 7 + 16, 400);
                PROPDESC_VIEW_FLAGS vf = PDVF_DEFAULT;
                if (SUCCEEDED(d->GetViewFlags(&vf))) p.right = (vf & PDVF_RIGHTALIGN) != 0;
                items.push_back({p, k});
            }
        }
        CoTaskMemFree(canon);
        CoTaskMemFree(disp);
        d->Release();
    }
    list->Release();
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        const int g = QString::compare(a.p.group, b.p.group, Qt::CaseInsensitive);
        return g != 0 ? g < 0 : QString::compare(a.p.title, b.p.title, Qt::CaseInsensitive) < 0;
    });
    for (const Item& it : items) {
        g_byId.insert(it.p.id, int(g_catalogue.size()));
        g_catalogue << it.p;
        g_keys.push_back(it.k);
    }
}

bool onNetwork(const QString& native)
{
    if (native.startsWith(QLatin1String("\\\\"))) return true;
    if (native.size() < 2 || native.at(1) != QLatin1Char(':')) return false;
    const std::wstring root = native.left(2).toStdWString() + L"\\";
    return GetDriveTypeW(root.c_str()) == DRIVE_REMOTE;
}

bool onlineOnly(const QString& native)
{
    const DWORD a = GetFileAttributesW(reinterpret_cast<LPCWSTR>(native.utf16()));
    if (a == INVALID_FILE_ATTRIBUTES) return false;
    return (a & (FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_OPEN | FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS)) != 0;
}

Val readOne(IPropertyStore* store, int index)
{
    Val v;
    PROPVARIANT pv;
    PropVariantInit(&pv);
    if (SUCCEEDED(store->GetValue(g_keys[size_t(index)], &pv)) && pv.vt != VT_EMPTY && pv.vt != VT_NULL) {
        PWSTR s = nullptr;
        if (SUCCEEDED(PSFormatForDisplayAlloc(g_keys[size_t(index)], pv, PDFF_DEFAULT, &s))) {
            v.text = fromWide(s).trimmed();
            CoTaskMemFree(s);
        }
        switch (pv.vt) {
        case VT_FILETIME: {
            FILETIME ft{};
            SYSTEMTIME st{};
            if (SUCCEEDED(PropVariantToFileTime(pv, PSTF_UTC, &ft)) && FileTimeToSystemTime(&ft, &st))
                v.sort = QDateTime(QDate(st.wYear, st.wMonth, st.wDay), QTime(st.wHour, st.wMinute, st.wSecond, st.wMilliseconds),
                                   QTimeZone::UTC);
            break;
        }
        case VT_I1: case VT_I2: case VT_I4: case VT_I8: case VT_INT: case VT_UI1: case VT_UI2: case VT_UI4:
        case VT_UI8: case VT_UINT: case VT_R4: case VT_R8: case VT_BOOL: {
            double d = 0;
            if (SUCCEEDED(PropVariantToDouble(pv, &d))) v.sort = d;
            break;
        }
        default: break;
        }
    }
    PropVariantClear(&pv);
    return v;
}

class ReadJob : public QRunnable
{
public:
    ReadJob(QString path, QString k) : m_path(std::move(path)), m_key(std::move(k)) {}
    void run() override
    {
        static thread_local bool com = false;
        if (!com) { CoInitializeEx(nullptr, COINIT_MULTITHREADED); com = true; }
        const QString native = QDir::toNativeSeparators(m_path);
        QDateTime mtime;
        {
            QMutexLocker lock(&g_mutex);
            mtime = g_cache.value(m_key).mtime;
        }
        const Options o = options();
        const bool skip = !o.enabled || (!o.network && onNetwork(native)) || (!o.cloud && onlineOnly(native));
        IPropertyStore* store = nullptr;
        if (!skip) {
            const GETPROPERTYSTOREFLAGS flags = o.cloud ? GETPROPERTYSTOREFLAGS(GPS_DEFAULT | GPS_OPENSLOWITEM) : GPS_DEFAULT;
            if (FAILED(SHGetPropertyStoreFromParsingName(reinterpret_cast<PCWSTR>(native.utf16()), nullptr, flags,
                                                         IID_PPV_ARGS(&store))))
                store = nullptr;
        }
        for (;;) {   // values asked for while this ran are read with the same store
            QSet<int> todo;
            {
                QMutexLocker lock(&g_mutex);
                auto it = g_cache.find(m_key);
                if (it == g_cache.end() || it->mtime != mtime || it->requested.isEmpty()) {
                    if (it != g_cache.end()) it->queued = false;
                    break;
                }
                todo = it->requested;
            }
            QHash<int, Val> got;
            for (int i : std::as_const(todo)) got.insert(i, store ? readOne(store, i) : Val());
            QMutexLocker lock(&g_mutex);
            auto it = g_cache.find(m_key);
            if (it == g_cache.end()) break;
            if (it->mtime != mtime) { it->queued = false; break; }   // the file changed meanwhile: the repaint asks again
            for (auto g = got.begin(); g != got.end(); ++g) it->vals.insert(g.key(), g.value());
            it->requested -= todo;
        }
        if (store) store->Release();
        ++g_reads;
        const QString path = m_path;
        QMetaObject::invokeMethod(notifier(), [path] { notifyLater(path); }, Qt::QueuedConnection);
    }

private:
    QString m_path, m_key;
};
#endif
} // namespace

Notifier* notifier()
{
    static Notifier* n = new Notifier;
    return n;
}

const QList<Prop>& catalogue()
{
    if (!g_built) {
        g_built = true;
#ifdef Q_OS_WIN
        buildCatalogue();
#endif
    }
    return g_catalogue;
}

int indexOf(const QString& id)
{
    catalogue();
    return g_byId.value(id, -1);
}

void setOptions(const Options& o)
{
    if (o.enabled == g_options.enabled && o.network == g_options.network && o.cloud == g_options.cloud) return;
    g_options = o;
    clear();
}

Options options() { return g_options; }

QString value(const QString& path, const QDateTime& modified, int index, QVariant* sortKey)
{
    if (sortKey) *sortKey = QVariant();
#ifdef Q_OS_WIN
    if (!g_options.enabled || index < 0 || index >= int(g_catalogue.size()) || path.isEmpty()) return QString();
    const QString k = key(path);
    QMutexLocker lock(&g_mutex);
    if (g_cache.size() > kMaxFiles) g_cache.clear();
    FileVals& f = g_cache[k];
    if (f.mtime != modified) {   // new, or the file changed: read again
        f.mtime = modified;
        f.vals.clear();
        f.requested.clear();
    }
    const auto it = f.vals.constFind(index);
    if (it != f.vals.constEnd()) {
        if (sortKey) *sortKey = it->sort.isValid() ? it->sort : QVariant(it->text);
        return it->text;
    }
    f.requested.insert(index);
    if (!f.queued) {
        f.queued = true;
        pool()->start(new ReadJob(path, k), ++g_seq);   // the newest request first (what is on screen now)
    }
#else
    Q_UNUSED(path) Q_UNUSED(modified) Q_UNUSED(index)
#endif
    return QString();
}

bool pending(const QString& path)
{
    QMutexLocker lock(&g_mutex);
    return g_cache.value(key(path)).queued;
}

void clear()
{
    QMutexLocker lock(&g_mutex);
    // files with a running job keep their entry (the job ends on its own); their values go
    for (auto it = g_cache.begin(); it != g_cache.end();) {
        if (it->queued) { it->vals.clear(); it->requested.clear(); it->mtime = QDateTime(); ++it; }
        else it = g_cache.erase(it);
    }
}

int readsDone() { return g_reads.load(); }

} // namespace ShellProps
