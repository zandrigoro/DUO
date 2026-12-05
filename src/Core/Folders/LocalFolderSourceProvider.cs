using Duo.Core.Model;

namespace Duo.Core.Folders;

/// <summary>Opens <see cref="FolderTarget"/>s as local directories.</summary>
public sealed class LocalFolderSourceProvider : IFolderSourceProvider
{
    public bool CanOpen(Target target) => target is FolderTarget;

    public IFolderSource Open(Target target) => target is FolderTarget folder
        ? new LocalFolderSource(folder)
        : throw new ArgumentException("Only folder targets are supported.", nameof(target));
}
