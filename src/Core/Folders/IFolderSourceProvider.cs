using Duo.Core.Model;

namespace Duo.Core.Folders;

/// <summary>Creates folder sources for the targets it knows. New kinds (archive, server, Trash, Recent...) plug in as new providers.</summary>
public interface IFolderSourceProvider
{
    bool CanOpen(Target target);

    IFolderSource Open(Target target);
}
