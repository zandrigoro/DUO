using Duo.Core.Model;

namespace Duo.Core.Folders;

/// <summary>The extension point: finds the provider for a target. The pane does not change when a provider is added.</summary>
public sealed class FolderSourceRegistry
{
    private readonly List<IFolderSourceProvider> _providers = [];

    /// <summary>A registry with the sources implemented so far (local folders only).</summary>
    public static FolderSourceRegistry CreateDefault()
    {
        var registry = new FolderSourceRegistry();
        registry.Register(new LocalFolderSourceProvider());
        return registry;
    }

    public void Register(IFolderSourceProvider provider)
    {
        ArgumentNullException.ThrowIfNull(provider);
        _providers.Add(provider);
    }

    /// <summary>Opens a source for the target. Returns null if no provider handles it.</summary>
    public IFolderSource? TryOpen(Target target)
    {
        ArgumentNullException.ThrowIfNull(target);
        IFolderSourceProvider? provider = _providers.FirstOrDefault(p => p.CanOpen(target));
        return provider?.Open(target);
    }
}
