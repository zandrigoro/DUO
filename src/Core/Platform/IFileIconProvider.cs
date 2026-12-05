namespace Duo.Core.Platform;

/// <summary>File and folder icons as the OS shows them.</summary>
public interface IFileIconProvider
{
    /// <summary>Returns the icon as PNG bytes of the given size in pixels, or null if the OS has none.</summary>
    Task<byte[]?> GetIconPngAsync(string path, int sizePx, CancellationToken cancellationToken);
}
