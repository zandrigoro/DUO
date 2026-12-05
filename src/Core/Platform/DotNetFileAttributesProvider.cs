namespace Duo.Core.Platform;

/// <summary>File attributes from .NET file APIs. On Linux and macOS, also the Unix permission bits.</summary>
/// <remarks>
/// .NET reports a name starting with "." as hidden on Linux and macOS, and read-only when the current user cannot write the file.
/// </remarks>
internal sealed class DotNetFileAttributesProvider : IFileAttributesProvider
{
    public FileAttributesInfo? GetAttributes(string path)
    {
        FileSystemInfo info = Directory.Exists(path) ? new DirectoryInfo(path) : new FileInfo(path);
        if (!info.Exists && info.LinkTarget is null)
        {
            return null;
        }

        FileAttributes attributes = info.Attributes;
        return new FileAttributesInfo
        {
            IsDirectory = attributes.HasFlag(FileAttributes.Directory),
            IsHidden = attributes.HasFlag(FileAttributes.Hidden),
            IsReadOnly = attributes.HasFlag(FileAttributes.ReadOnly),
            IsSystem = attributes.HasFlag(FileAttributes.System),
            IsArchive = attributes.HasFlag(FileAttributes.Archive),
            IsSymbolicLink = info.LinkTarget is not null,
            UnixMode = OperatingSystem.IsWindows() ? null : info.UnixFileMode,
        };
    }
}
