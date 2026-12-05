namespace Duo.Core.Platform;

// Explicit "not implemented yet" stubs. Each member throws PlatformFeatureNotImplementedException
// naming the feature and the OS; nothing silently does nothing.
// PlatformServices creates one set per OS; replace a stub with a real per-OS class when the feature is built.

internal sealed class NotImplementedTrash(PlatformOs os) : ITrash
{
    public Task MoveToTrashAsync(string path, CancellationToken cancellationToken) =>
        throw new PlatformFeatureNotImplementedException("Trash", os);
}

internal sealed class NotImplementedDefaultAppLauncher(PlatformOs os) : IDefaultAppLauncher
{
    public Task OpenAsync(string pathOrUrl, CancellationToken cancellationToken) =>
        throw new PlatformFeatureNotImplementedException("Open with default application", os);
}

internal sealed class NotImplementedFileIconProvider(PlatformOs os) : IFileIconProvider
{
    public Task<byte[]?> GetIconPngAsync(string path, int sizePx, CancellationToken cancellationToken) =>
        throw new PlatformFeatureNotImplementedException("File icons", os);
}

internal sealed class NotImplementedCredentialStore(PlatformOs os) : ICredentialStore
{
    public Task SaveAsync(string key, string secret, CancellationToken cancellationToken) =>
        throw new PlatformFeatureNotImplementedException("Credential store", os);

    public Task<string?> ReadAsync(string key, CancellationToken cancellationToken) =>
        throw new PlatformFeatureNotImplementedException("Credential store", os);

    public Task DeleteAsync(string key, CancellationToken cancellationToken) =>
        throw new PlatformFeatureNotImplementedException("Credential store", os);
}

internal sealed class NotImplementedFileIdentityProvider(PlatformOs os) : IFileIdentityProvider
{
    public FileIdentity? GetIdentity(string path) =>
        throw new PlatformFeatureNotImplementedException("File identity", os);
}

internal sealed class NotImplementedCloudFileStateProvider(PlatformOs os) : ICloudFileStateProvider
{
    public CloudFileState GetState(string path) =>
        throw new PlatformFeatureNotImplementedException("Cloud file state", os);
}

internal sealed class NotImplementedShellIntegration(PlatformOs os) : IShellIntegration
{
    public Task ShowContextMenuAsync(IReadOnlyList<string> paths, int screenX, int screenY, CancellationToken cancellationToken) =>
        throw new PlatformFeatureNotImplementedException("Shell integration", os);
}
