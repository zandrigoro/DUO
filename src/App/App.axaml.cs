using Avalonia;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Markup.Xaml;
using Avalonia.Styling;
using Duo.App.Resources;
using Duo.App.ViewModels;
using Duo.Core.Layout;
using Duo.Core.Model;

namespace Duo.App;

public partial class App : Application
{
    public override void Initialize() => AvaloniaXamlLoader.Load(this);

    public override void OnFrameworkInitializationCompleted()
    {
        if (ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop)
        {
            var state = new WindowLayoutState(CreateStartWorkspace());
            ApplyTheme(state.Theme);
            state.Changed += (_, _) => ApplyTheme(state.Theme);
            desktop.MainWindow = new MainWindow { DataContext = new MainWindowViewModel(state) };
        }

        base.OnFrameworkInitializationCompleted();
    }

    /// <summary>A start workspace with different folders in the two panes, so a swap is visible.
    /// Saving and restoring workspaces is a later task.</summary>
    private static Workspace CreateStartWorkspace()
    {
        var workspace = new Workspace { Name = Strings.DefaultWorkspaceName };
        workspace.Left.TabSets.Add(StartTabSet(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile)));
        workspace.Right.TabSets.Add(StartTabSet(Path.GetTempPath()));
        return workspace;
    }

    private static TabSet StartTabSet(string path) => new()
    {
        Name = Strings.DefaultTabSetName,
        Tabs = [new Tab(new FolderTarget { Path = path })],
    };

    private void ApplyTheme(ThemeChoice theme) => RequestedThemeVariant = theme switch
    {
        ThemeChoice.Light => ThemeVariant.Light,
        ThemeChoice.Dark => ThemeVariant.Dark,
        _ => ThemeVariant.Default,
    };
}
