namespace Duo.Core.Platform;

/// <summary>Opens a file, folder or URL with the application the OS has for it.</summary>
public interface IDefaultAppLauncher
{
    Task OpenAsync(string pathOrUrl, CancellationToken cancellationToken);
}
