namespace Duo.Core.Platform;

/// <summary>Integration with the OS shell, for example the native context menu of files.</summary>
public interface IShellIntegration
{
    /// <summary>Shows the OS context menu for the given paths at a screen position in pixels.</summary>
    Task ShowContextMenuAsync(IReadOnlyList<string> paths, int screenX, int screenY, CancellationToken cancellationToken);
}
