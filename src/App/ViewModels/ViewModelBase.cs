using System.ComponentModel;
using System.Runtime.CompilerServices;

namespace Duo.App.ViewModels;

/// <summary>Minimal property change notification for view models.</summary>
public abstract class ViewModelBase : INotifyPropertyChanged
{
    public event PropertyChangedEventHandler? PropertyChanged;

    protected void Raise([CallerMemberName] string? name = null) =>
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));

    protected void Raise(params string[] names)
    {
        foreach (string name in names)
        {
            Raise(name);
        }
    }
}
