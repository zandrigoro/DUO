#include "duo/core/platform/platform_services.h"

#include "not_implemented_stubs.h"
#include "qt_known_folders_provider.h"
#include "qt_volume_provider.h"

#if defined(Q_OS_WIN)
#include "windows/windows_file_attributes_provider.h"
#else
#include "qt_file_attributes_provider.h"
#endif

namespace duo::core::platform {

PlatformServices PlatformServices::createForCurrentOs()
{
    const PlatformOs os = currentOs();
    PlatformServices services(os);

    // Implemented on every OS.
    services.m_volumes = std::make_unique<QtVolumeProvider>();
    services.m_knownFolders = std::make_unique<QtKnownFoldersProvider>();
#if defined(Q_OS_WIN)
    services.m_attributes = std::make_unique<WindowsFileAttributesProvider>();
#else
    services.m_attributes = std::make_unique<QtFileAttributesProvider>();
#endif

    // Not implemented yet on any OS: explicit stubs that throw.
    services.m_trash = std::make_unique<stubs::StubTrash>(os);
    services.m_launcher = std::make_unique<stubs::StubDefaultAppLauncher>(os);
    services.m_icons = std::make_unique<stubs::StubFileIconProvider>(os);
    services.m_credentials = std::make_unique<stubs::StubCredentialStore>(os);
    services.m_identity = std::make_unique<stubs::StubFileIdentityProvider>(os);
    services.m_cloud = std::make_unique<stubs::StubCloudFileStateProvider>(os);
    services.m_shell = std::make_unique<stubs::StubShellIntegration>(os);
    return services;
}

} // namespace duo::core::platform
