#pragma once

#include <QString>

#include <optional>

namespace duo::core::platform {

// The OS credential store (Windows Credential Manager, macOS Keychain, Secret Service on Linux).
class CredentialStore
{
public:
    virtual ~CredentialStore() = default;

    virtual void save(const QString &key, const QString &secret) = 0;
    virtual std::optional<QString> read(const QString &key) = 0;
    virtual void remove(const QString &key) = 0;
};

} // namespace duo::core::platform
