#pragma once

#include "duo/core/platform/cloud_file_state_provider.h"
#include "duo/core/platform/credential_store.h"
#include "duo/core/platform/default_app_launcher.h"
#include "duo/core/platform/file_attributes_provider.h"
#include "duo/core/platform/file_icon_provider.h"
#include "duo/core/platform/file_identity_provider.h"
#include "duo/core/platform/known_folders.h"
#include "duo/core/platform/platform_os.h"
#include "duo/core/platform/shell_integration.h"
#include "duo/core/platform/trash.h"
#include "duo/core/platform/volume_provider.h"

#include <memory>

namespace duo::core::platform {

// All OS services, one implementation set per OS, chosen once at startup.
// Members without an implementation on this OS throw NotImplementedError.
class PlatformServices
{
public:
    static PlatformServices createForCurrentOs();

    PlatformOs os() const { return m_os; }

    Trash &trash() const { return *m_trash; }
    // Shared: it is used on worker threads.
    std::shared_ptr<DefaultAppLauncher> defaultAppLauncher() const { return m_launcher; }
    FileIconProvider &fileIcons() const { return *m_icons; }
    VolumeProvider &volumes() const { return *m_volumes; }
    KnownFoldersProvider &knownFolders() const { return *m_knownFolders; }
    CredentialStore &credentials() const { return *m_credentials; }
    FileIdentityProvider &fileIdentity() const { return *m_identity; }
    CloudFileStateProvider &cloudFileState() const { return *m_cloud; }
    FileAttributesProvider &fileAttributes() const { return *m_attributes; }
    ShellIntegration &shell() const { return *m_shell; }

private:
    explicit PlatformServices(PlatformOs os) : m_os(os) {}

    PlatformOs m_os;
    std::unique_ptr<Trash> m_trash;
    std::shared_ptr<DefaultAppLauncher> m_launcher;
    std::unique_ptr<FileIconProvider> m_icons;
    std::unique_ptr<VolumeProvider> m_volumes;
    std::unique_ptr<KnownFoldersProvider> m_knownFolders;
    std::unique_ptr<CredentialStore> m_credentials;
    std::unique_ptr<FileIdentityProvider> m_identity;
    std::unique_ptr<CloudFileStateProvider> m_cloud;
    std::unique_ptr<FileAttributesProvider> m_attributes;
    std::unique_ptr<ShellIntegration> m_shell;
};

} // namespace duo::core::platform
