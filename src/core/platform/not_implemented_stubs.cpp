#include "not_implemented_stubs.h"

namespace duo::core::platform::stubs {

void StubTrash::moveToTrash(const QString &)
{
    throw NotImplementedError(QStringLiteral("Trash"), m_os);
}

void StubDefaultAppLauncher::openPath(const QString &)
{
    throw NotImplementedError(QStringLiteral("Open with default app"), m_os);
}

void StubDefaultAppLauncher::openUrl(const QUrl &)
{
    throw NotImplementedError(QStringLiteral("Open with default app"), m_os);
}

QByteArray StubFileIconProvider::iconPng(const QString &, int)
{
    throw NotImplementedError(QStringLiteral("File icons"), m_os);
}

void StubCredentialStore::save(const QString &, const QString &)
{
    throw NotImplementedError(QStringLiteral("Credential store"), m_os);
}

std::optional<QString> StubCredentialStore::read(const QString &)
{
    throw NotImplementedError(QStringLiteral("Credential store"), m_os);
}

void StubCredentialStore::remove(const QString &)
{
    throw NotImplementedError(QStringLiteral("Credential store"), m_os);
}

std::optional<FileIdentity> StubFileIdentityProvider::identity(const QString &)
{
    throw NotImplementedError(QStringLiteral("File identity"), m_os);
}

CloudFileState StubCloudFileStateProvider::state(const QString &)
{
    throw NotImplementedError(QStringLiteral("Cloud file state"), m_os);
}

void StubShellIntegration::showContextMenu(const QStringList &, QPoint)
{
    throw NotImplementedError(QStringLiteral("Shell integration"), m_os);
}

} // namespace duo::core::platform::stubs
