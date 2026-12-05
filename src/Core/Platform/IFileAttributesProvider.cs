namespace Duo.Core.Platform;

/// <summary>File attributes. <see cref="UnixMode"/> is set on Linux and macOS only.</summary>
public sealed record FileAttributesInfo
{
    public bool IsDirectory { get; init; }

    public bool IsHidden { get; init; }

    public bool IsReadOnly { get; init; }

    public bool IsSystem { get; init; }

    public bool IsArchive { get; init; }

    public bool IsSymbolicLink { get; init; }

    public UnixFileMode? UnixMode { get; init; }
}

/// <summary>Reads file attributes.</summary>
public interface IFileAttributesProvider
{
    /// <summary>Returns null if the file or folder does not exist.</summary>
    FileAttributesInfo? GetAttributes(string path);
}
