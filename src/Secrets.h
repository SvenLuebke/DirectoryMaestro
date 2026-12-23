// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QString>
#include <functional>
#include <memory>
#include <optional>

// Passwords and passphrases in the system's credential store, never in Directory Maestro's own files:
//   Windows: Credential Manager (generic credentials named "DirectoryMaestro/<key>")
//   Linux:   the Secret Service (GNOME Keyring, KWallet, KeePassXC, ...) through libsecret,
//            loaded at run time; without it nothing can be saved and Directory Maestro asks when connecting.
//   macOS:   Keychain generic passwords under service "org.directorymaestro.sftp".
// The calls may block for a moment (the store may ask to be unlocked): prefer worker threads.
namespace Secrets {

bool available();
QString storeName();          // for the person: "Windows Credential Manager", ...
bool store(const QString& key, const QString& secret, QString* err = nullptr);
std::optional<QString> load(const QString& key);
bool remove(const QString& key);

// Tests: a store of their own (in memory); nullptr = the system's again.
class Backend
{
public:
    virtual ~Backend() = default;
    virtual bool store(const QString& key, const QString& secret) = 0;
    virtual std::optional<QString> load(const QString& key) = 0;
    virtual bool remove(const QString& key) = 0;
};
void setBackend(std::shared_ptr<Backend> b);

} // namespace Secrets
