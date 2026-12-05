namespace Duo.Core.Folders;

/// <summary>What a folder source allows besides reading.</summary>
[Flags]
public enum FolderCapabilities
{
    None = 0,

    /// <summary>New files and folders can be created.</summary>
    Create = 1,

    Rename = 2,

    Delete = 4,

    /// <summary>Objects can be copied or moved into it.</summary>
    Write = 8,

    All = Create | Rename | Delete | Write,
}
