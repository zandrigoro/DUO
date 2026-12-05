using System.Globalization;
using Duo.App.Resources;
using Duo.Core.Layout;

namespace Duo.App.ViewModels;

/// <summary>
/// Shows <see cref="WindowLayoutState"/> in the main window. Holds no copy of the layout state:
/// every property is read from Core, every command calls a Core operation.
/// </summary>
public sealed class MainWindowViewModel : ViewModelBase
{
    private readonly WindowLayoutState _state;

    public MainWindowViewModel(WindowLayoutState state)
    {
        _state = state;
        Left = new PaneViewModel(state, PaneSide.Left);
        Right = new PaneViewModel(state, PaneSide.Right);
        CycleModeCommand = new RelayCommand(state.CycleMode);
        SwapCommand = new RelayCommand(state.SwapPanes);
        state.Changed += (_, _) => Refresh();
    }

    public PaneViewModel Left { get; }

    public PaneViewModel Right { get; }

    public RelayCommand CycleModeCommand { get; }

    public RelayCommand SwapCommand { get; }

    public string WorkspaceName => _state.Workspace.Name;

    public string ModeButtonText => _state.IsOnePaneForced
        ? string.Format(CultureInfo.CurrentCulture, Strings.ModeForcedOneFormat, ModeName(_state.ChosenMode))
        : ModeName(_state.ChosenMode);

    /// <summary>Rows of the pane grid: two only when stacked.</summary>
    public int PaneRows => _state.EffectiveMode == PaneLayoutMode.Stacked ? 2 : 1;

    /// <summary>Columns of the pane grid: two only when side by side.</summary>
    public int PaneColumns => _state.EffectiveMode == PaneLayoutMode.SideBySide ? 2 : 1;

    public bool IsSystemTheme
    {
        get => _state.Theme == ThemeChoice.System;
        set => SetTheme(value, ThemeChoice.System);
    }

    public bool IsLightTheme
    {
        get => _state.Theme == ThemeChoice.Light;
        set => SetTheme(value, ThemeChoice.Light);
    }

    public bool IsDarkTheme
    {
        get => _state.Theme == ThemeChoice.Dark;
        set => SetTheme(value, ThemeChoice.Dark);
    }

    /// <summary>The window reports the height of its content area here.</summary>
    public void ReportWindowHeight(double height) => _state.SetWindowHeight(height);

    private void SetTheme(bool selected, ThemeChoice theme)
    {
        if (selected)
        {
            _state.SetTheme(theme);
        }
    }

    private void Refresh()
    {
        Raise(nameof(WorkspaceName), nameof(ModeButtonText), nameof(PaneRows), nameof(PaneColumns),
            nameof(IsSystemTheme), nameof(IsLightTheme), nameof(IsDarkTheme));
        Left.Refresh();
        Right.Refresh();
    }

    private static string ModeName(PaneLayoutMode mode) => mode switch
    {
        PaneLayoutMode.SideBySide => Strings.ModeSideBySide,
        PaneLayoutMode.Stacked => Strings.ModeStacked,
        _ => Strings.ModeOne,
    };
}
