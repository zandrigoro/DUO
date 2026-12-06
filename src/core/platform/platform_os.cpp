#include "duo/core/platform/not_implemented_error.h"
#include "duo/core/platform/path_case.h"
#include "duo/core/platform/platform_os.h"

namespace duo::core::platform {

PlatformOs currentOs()
{
#if defined(Q_OS_WIN)
    return PlatformOs::Windows;
#elif defined(Q_OS_MACOS)
    return PlatformOs::MacOS;
#elif defined(Q_OS_LINUX)
    return PlatformOs::Linux;
#else
#error "DUO supports Windows, macOS and Linux only"
#endif
}

QString osName(PlatformOs os)
{
    switch (os) {
    case PlatformOs::Windows:
        return QStringLiteral("Windows");
    case PlatformOs::MacOS:
        return QStringLiteral("macOS");
    case PlatformOs::Linux:
        return QStringLiteral("Linux");
    }
    return {};
}

Qt::CaseSensitivity defaultPathCaseSensitivity(const QString &path)
{
    Q_UNUSED(path);
    return currentOs() == PlatformOs::Linux ? Qt::CaseSensitive : Qt::CaseInsensitive;
}

NotImplementedError::NotImplementedError(const QString &feature, PlatformOs os)
    : std::runtime_error(
          QStringLiteral("%1 is not implemented yet on %2").arg(feature, osName(os)).toStdString()),
      m_feature(feature), m_os(os)
{
}

} // namespace duo::core::platform
