namespace Duo.Core.Platform;

/// <summary>The OS credential store (Windows Credential Manager, macOS Keychain, Secret Service on Linux).</summary>
public interface ICredentialStore
{
    Task SaveAsync(string key, string secret, CancellationToken cancellationToken);

    Task<string?> ReadAsync(string key, CancellationToken cancellationToken);

    Task DeleteAsync(string key, CancellationToken cancellationToken);
}
