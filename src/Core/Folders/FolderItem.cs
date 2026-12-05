namespace Duo.Core.Folders;

/// <summary>One object in a folder listing. Plain data from any folder source.</summary>
public sealed record FolderItem
{
    public required string Name { get; init; }

    public bool IsFolder { get; init; }

    /// <summary>Size in bytes; null for folders or when the source does not know it.</summary>
    public long? Size { get; init; }

    public DateTime? LastWriteTimeUtc { get; init; }
}
