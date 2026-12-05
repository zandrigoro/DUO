namespace Duo.Core.Platform;

/// <summary>The OS Trash (Recycle Bin).</summary>
public interface ITrash
{
    Task MoveToTrashAsync(string path, CancellationToken cancellationToken);
}
