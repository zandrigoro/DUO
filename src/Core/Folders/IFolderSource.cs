using Duo.Core.Model;

namespace Duo.Core.Folders;

/// <summary>
/// The folder contract. A folder, an archive, a server, a cloud folder, a search result or a collection
/// all look the same to the pane: a list of objects that can be read, refreshed and, if allowed, changed.
/// The pane only talks to this interface and never asks which kind of source it is.
/// </summary>
public interface IFolderSource
{
    /// <summary>The target this source reads.</summary>
    Target Target { get; }

    /// <summary>What is allowed besides reading (create, rename, delete, write).</summary>
    FolderCapabilities Capabilities { get; }

    /// <summary>Reads the list of objects. Throws <see cref="OperationCanceledException"/> when cancelled.</summary>
    Task<FolderReadResult> ReadAsync(CancellationToken cancellationToken);

    /// <summary>Reads the list again, dropping anything the source cached.</summary>
    Task<FolderReadResult> RefreshAsync(CancellationToken cancellationToken);
}
