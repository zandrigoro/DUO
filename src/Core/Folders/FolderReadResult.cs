using Duo.Core.Model;

namespace Duo.Core.Folders;

/// <summary>
/// Result of reading a folder source. A missing or unreachable source is a normal result
/// (<see cref="IsAvailable"/> false), not an exception for the caller.
/// </summary>
public sealed class FolderReadResult
{
    private FolderReadResult(IReadOnlyList<FolderItem> items, UnavailableReason? reason)
    {
        Items = items;
        UnavailableReason = reason;
    }

    public IReadOnlyList<FolderItem> Items { get; }

    public UnavailableReason? UnavailableReason { get; }

    public bool IsAvailable => UnavailableReason is null;

    public static FolderReadResult Available(IReadOnlyList<FolderItem> items) => new(items, null);

    public static FolderReadResult Unavailable(UnavailableReason reason) => new([], reason);
}
