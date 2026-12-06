#pragma once

#include "duo/core/platform/cloud_file_state_provider.h"
#include "duo/core/platform/credential_store.h"
#include "duo/core/platform/default_app_launcher.h"
#include "duo/core/platform/file_icon_provider.h"
#include "duo/core/platform/file_identity_provider.h"
#include "duo/core/platform/not_implemented_error.h"
#include "duo/core/platform/shell_integration.h"
#include "duo/core/platform/trash.h"

// Explicit "not implemented yet" stubs. One class per interface, told which OS it stands in
// for; every member throws NotImplementedError. Replaced per OS by real implementations later.
namespace duo::core::platform::stubs {

class StubTrash final : public Trash
{
public:
    explicit StubTrash(PlatformOs os) : m_os(os) {}
    void moveToTrash(const QString &) override;

private:
    PlatformOs m_os;
};

class StubDefaultAppLauncher final : public DefaultAppLauncher
{
public:
    explicit StubDefaultAppLauncher(PlatformOs os) : m_os(os) {}
    void openPath(const QString &) override;
    void openUrl(const QUrl &) override;

private:
    PlatformOs m_os;
};

class StubFileIconProvider final : public FileIconProvider
{
public:
    explicit StubFileIconProvider(PlatformOs os) : m_os(os) {}
    QByteArray iconPng(const QString &, int) override;

private:
    PlatformOs m_os;
};

class StubCredentialStore final : public CredentialStore
{
public:
    explicit StubCredentialStore(PlatformOs os) : m_os(os) {}
    void save(const QString &, const QString &) override;
    std::optional<QString> read(const QString &) override;
    void remove(const QString &) override;

private:
    PlatformOs m_os;
};

class StubFileIdentityProvider final : public FileIdentityProvider
{
public:
    explicit StubFileIdentityProvider(PlatformOs os) : m_os(os) {}
    std::optional<FileIdentity> identity(const QString &) override;

private:
    PlatformOs m_os;
};

class StubCloudFileStateProvider final : public CloudFileStateProvider
{
public:
    explicit StubCloudFileStateProvider(PlatformOs os) : m_os(os) {}
    CloudFileState state(const QString &) override;

private:
    PlatformOs m_os;
};

class StubShellIntegration final : public ShellIntegration
{
public:
    explicit StubShellIntegration(PlatformOs os) : m_os(os) {}
    void showContextMenu(const QStringList &, QPoint) override;

private:
    PlatformOs m_os;
};

} // namespace duo::core::platform::stubs
