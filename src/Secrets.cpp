// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Secrets.h"

#include <QCoreApplication>
#include <QMutex>

#ifdef Q_OS_WIN
#include <windows.h>
#include <wincred.h>
#elif defined(Q_OS_MACOS)
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#elif defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
#include <QLibrary>
#define DIRMAESTRO_SECRET_SERVICE
#endif

namespace Secrets {

namespace {
QMutex g_mutex;
std::shared_ptr<Backend> g_backend;
std::shared_ptr<Backend> testBackend()
{
    QMutexLocker l(&g_mutex);
    return g_backend;
}
} // namespace

void setBackend(std::shared_ptr<Backend> b)
{
    QMutexLocker l(&g_mutex);
    g_backend = std::move(b);
}

#ifdef Q_OS_WIN
// ------------------------------------------------------------------ Windows Credential Manager

static std::wstring target(const QString& key)
{
    return (QStringLiteral("DirectoryMaestro/") + key).toStdWString();
}

static bool sysAvailable() { return true; }
static QString sysName() { return QCoreApplication::translate("Secrets", "Windows Credential Manager"); }

static bool sysStore(const QString& key, const QString& secret, QString* err)
{
    std::wstring t = target(key);
    std::wstring user = L"DirectoryMaestro";
    const std::wstring blob = secret.toStdWString();
    CREDENTIALW c{};
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = t.data();
    c.CredentialBlobSize = DWORD(blob.size() * sizeof(wchar_t));
    c.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<wchar_t*>(blob.data()));
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;
    c.UserName = user.data();
    if (CredWriteW(&c, 0)) return true;
    if (err) *err = QCoreApplication::translate("Secrets", "Windows error %1").arg(GetLastError());
    return false;
}

static std::optional<QString> sysLoad(const QString& key)
{
    const std::wstring t = target(key);
    PCREDENTIALW c = nullptr;
    if (!CredReadW(t.c_str(), CRED_TYPE_GENERIC, 0, &c)) return std::nullopt;
    const QString s = QString::fromWCharArray(reinterpret_cast<const wchar_t*>(c->CredentialBlob),
                                              int(c->CredentialBlobSize / sizeof(wchar_t)));
    CredFree(c);
    return s;
}

static bool sysRemove(const QString& key)
{
    const std::wstring t = target(key);
    return CredDeleteW(t.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
}

#elif defined(Q_OS_MACOS)
// ------------------------------------------------------------------ macOS Keychain

namespace {
CFStringRef cfString(const QString& s)
{
    const QByteArray u = s.toUtf8();
    return CFStringCreateWithBytes(kCFAllocatorDefault,
                                   reinterpret_cast<const UInt8*>(u.constData()),
                                   u.size(), kCFStringEncodingUTF8, false);
}

CFStringRef serviceName()
{
    return CFSTR("org.directorymaestro.sftp");
}
}

static bool sysAvailable() { return true; }
static QString sysName() { return QCoreApplication::translate("Secrets", "macOS Keychain"); }

static bool sysStore(const QString& key, const QString& secret, QString* err)
{
    CFStringRef account = cfString(key);
    CFStringRef service = serviceName();
    const QByteArray value = secret.toUtf8();
    CFDataRef data = CFDataCreate(kCFAllocatorDefault,
                                  reinterpret_cast<const UInt8*>(value.constData()),
                                  value.size());

    const void* keys[] = { kSecClass, kSecAttrService, kSecAttrAccount, kSecValueData };
    const void* values[] = { kSecClassGenericPassword, service, account, data };
    CFDictionaryRef query = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 4,
                                               &kCFCopyStringDictionaryKeyCallBacks,
                                               &kCFTypeDictionaryValueCallBacks);
    SecItemDelete(query);
    OSStatus status = SecItemAdd(query, nullptr);

    CFRelease(query);
    CFRelease(data);
    CFRelease(account);

    if (status == errSecSuccess) return true;
    if (err) *err = QStringLiteral("macOS Keychain error %1").arg(static_cast<int>(status));
    return false;
}

static std::optional<QString> sysLoad(const QString& key)
{
    CFStringRef account = cfString(key);
    CFStringRef service = serviceName();
    const void* keys[] = { kSecClass, kSecAttrService, kSecAttrAccount,
                           kSecReturnData, kSecMatchLimit };
    const void* values[] = { kSecClassGenericPassword, service, account,
                             kCFBooleanTrue, kSecMatchLimitOne };
    CFDictionaryRef query = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 5,
                                               &kCFCopyStringDictionaryKeyCallBacks,
                                               &kCFTypeDictionaryValueCallBacks);
    CFDataRef data = nullptr;
    OSStatus status = SecItemCopyMatching(query, reinterpret_cast<CFTypeRef*>(&data));
    CFRelease(query);
    CFRelease(account);

    if (status != errSecSuccess || !data) return std::nullopt;
    const QString secret = QString::fromUtf8(
        reinterpret_cast<const char*>(CFDataGetBytePtr(data)), CFDataGetLength(data));
    CFRelease(data);
    return secret;
}

static bool sysRemove(const QString& key)
{
    CFStringRef account = cfString(key);
    CFStringRef service = serviceName();
    const void* keys[] = { kSecClass, kSecAttrService, kSecAttrAccount };
    const void* values[] = { kSecClassGenericPassword, service, account };
    CFDictionaryRef query = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 3,
                                               &kCFCopyStringDictionaryKeyCallBacks,
                                               &kCFTypeDictionaryValueCallBacks);
    OSStatus status = SecItemDelete(query);
    CFRelease(query);
    CFRelease(account);
    return status == errSecSuccess || status == errSecItemNotFound;
}

#elif defined(DIRMAESTRO_SECRET_SERVICE)
// ------------------------------------------------------------------ libsecret (loaded at run time)
// Only the stable C ABI of libsecret-1 is used, so no headers (or package) are needed to build.

namespace {
struct SchemaAttribute { const char* name; int type; };
struct Schema {
    const char* name;
    int flags;
    SchemaAttribute attributes[32];
    int reserved;
    void* reserved1; void* reserved2; void* reserved3; void* reserved4;
    void* reserved5; void* reserved6; void* reserved7;
};
struct GErrorC { unsigned int domain; int code; char* message; };

using StoreFn = int (*)(const Schema*, const char* collection, const char* label, const char* password,
                        void* cancellable, GErrorC** error, ...);
using LookupFn = char* (*)(const Schema*, void* cancellable, GErrorC** error, ...);
using ClearFn = int (*)(const Schema*, void* cancellable, GErrorC** error, ...);
using FreeFn = void (*)(char*);
using ErrorFreeFn = void (*)(GErrorC*);

struct Lib {
    StoreFn store = nullptr;
    LookupFn lookup = nullptr;
    ClearFn clear = nullptr;
    FreeFn free = nullptr;
    ErrorFreeFn errorFree = nullptr;
    bool ok() const { return store && lookup && clear && free; }
};

const Lib& lib()
{
    static const Lib l = [] {
        Lib x;
        QLibrary secret(QStringLiteral("secret-1"), 0);
        if (!secret.load()) return x;
        x.store = reinterpret_cast<StoreFn>(secret.resolve("secret_password_store_sync"));
        x.lookup = reinterpret_cast<LookupFn>(secret.resolve("secret_password_lookup_sync"));
        x.clear = reinterpret_cast<ClearFn>(secret.resolve("secret_password_clear_sync"));
        x.free = reinterpret_cast<FreeFn>(secret.resolve("secret_password_free"));
        QLibrary glib(QStringLiteral("glib-2.0"), 0);
        if (glib.load()) x.errorFree = reinterpret_cast<ErrorFreeFn>(glib.resolve("g_error_free"));
        return x;
    }();
    return l;
}

const Schema* schema()
{
    static const Schema s = [] {
        Schema x{};
        x.name = "org.directorymaestro.Secret";
        x.flags = 0;                         // SECRET_SCHEMA_NONE
        x.attributes[0] = {"key", 0};        // SECRET_SCHEMA_ATTRIBUTE_STRING
        x.attributes[1] = {nullptr, 0};
        return x;
    }();
    return &s;
}

QString takeError(GErrorC* e)
{
    if (!e) return {};
    const QString m = QString::fromUtf8(e->message);
    if (lib().errorFree) lib().errorFree(e);
    return m;
}
} // namespace

static bool sysAvailable() { return lib().ok(); }
static QString sysName() { return QCoreApplication::translate("Secrets", "the system keyring (Secret Service)"); }

static bool sysStore(const QString& key, const QString& secret, QString* err)
{
    if (!lib().ok()) { if (err) *err = QCoreApplication::translate("Secrets", "libsecret is not installed"); return false; }
    const QByteArray k = key.toUtf8(), s = secret.toUtf8();
    const QByteArray label = ("Directory Maestro: " + key).toUtf8();
    GErrorC* e = nullptr;
    const int ok = lib().store(schema(), nullptr, label.constData(), s.constData(), nullptr, &e,
                               "key", k.constData(), static_cast<const char*>(nullptr));
    const QString m = takeError(e);
    if (!ok && err) *err = m.isEmpty() ? QCoreApplication::translate("Secrets", "the keyring refused it") : m;
    return ok;
}

static std::optional<QString> sysLoad(const QString& key)
{
    if (!lib().ok()) return std::nullopt;
    const QByteArray k = key.toUtf8();
    GErrorC* e = nullptr;
    char* p = lib().lookup(schema(), nullptr, &e, "key", k.constData(), static_cast<const char*>(nullptr));
    takeError(e);
    if (!p) return std::nullopt;
    const QString s = QString::fromUtf8(p);
    lib().free(p);
    return s;
}

static bool sysRemove(const QString& key)
{
    if (!lib().ok()) return false;
    const QByteArray k = key.toUtf8();
    GErrorC* e = nullptr;
    lib().clear(schema(), nullptr, &e, "key", k.constData(), static_cast<const char*>(nullptr));
    return takeError(e).isEmpty();
}

#else
// ------------------------------------------------------------------ nothing (macOS for now)
static bool sysAvailable() { return false; }
static QString sysName() { return QCoreApplication::translate("Secrets", "no credential store"); }
static bool sysStore(const QString&, const QString&, QString* err)
{
    if (err) *err = QCoreApplication::translate("Secrets", "no credential store on this system");
    return false;
}
static std::optional<QString> sysLoad(const QString&) { return std::nullopt; }
static bool sysRemove(const QString&) { return false; }
#endif

bool available() { return testBackend() ? true : sysAvailable(); }
QString storeName() { return testBackend() ? QStringLiteral("test store") : sysName(); }

bool store(const QString& key, const QString& secret, QString* err)
{
    if (auto b = testBackend()) return b->store(key, secret);
    return sysStore(key, secret, err);
}

std::optional<QString> load(const QString& key)
{
    if (auto b = testBackend()) return b->load(key);
    return sysLoad(key);
}

bool remove(const QString& key)
{
    if (auto b = testBackend()) return b->remove(key);
    return sysRemove(key);
}

} // namespace Secrets
