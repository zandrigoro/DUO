using Duo.Core.Model;

namespace Duo.Core.Layout;

/// <summary>
/// Layout state of one window: the workspace it shows, the pane mode the user chose,
/// the active pane and the theme. Lives in Core; the window only shows it (SPEC section 4, principle 1).
/// </summary>
public sealed class WindowLayoutState
{
    public WindowLayoutState(Workspace workspace)
    {
        ArgumentNullException.ThrowIfNull(workspace);
        Workspace = workspace;
    }

    /// <summary>Raised after any change of this state or of the panes' content (swap).</summary>
    public event EventHandler? Changed;

    public Workspace Workspace { get; }

    /// <summary>The mode the user chose. The automatic rule never overwrites it.</summary>
    public PaneLayoutMode ChosenMode { get; private set; } = PaneLayoutMode.SideBySide;

    public PaneSide ActivePane { get; private set; } = PaneSide.Left;

    public ThemeChoice Theme { get; private set; } = ThemeChoice.System;

    /// <summary>Height of the window content area as last reported by the window; null until reported.</summary>
    public double? WindowHeight { get; private set; }

    /// <summary>The mode actually shown, from <see cref="LayoutPolicy"/>.</summary>
    public PaneLayoutMode EffectiveMode => LayoutPolicy.EffectiveMode(ChosenMode, WindowHeight);

    /// <summary>True when the window is too low and one pane is shown regardless of the chosen mode.</summary>
    public bool IsOnePaneForced => EffectiveMode == PaneLayoutMode.One && ChosenMode != PaneLayoutMode.One;

    /// <summary>Goes to the next chosen mode: side by side -> stacked -> one -> side by side.</summary>
    public void CycleMode()
    {
        ChosenMode = LayoutPolicy.Next(ChosenMode);
        OnChanged();
    }

    /// <summary>Exchanges the content of the two panes. The active pane stays at the same position.</summary>
    public void SwapPanes()
    {
        Workspace.SwapPanes();
        OnChanged();
    }

    public void SetActivePane(PaneSide side)
    {
        if (ActivePane == side)
        {
            return;
        }

        ActivePane = side;
        OnChanged();
    }

    public void SetTheme(ThemeChoice theme)
    {
        if (Theme == theme)
        {
            return;
        }

        Theme = theme;
        OnChanged();
    }

    /// <summary>The window reports its content height here so the effective mode can be decided.</summary>
    public void SetWindowHeight(double height)
    {
        if (WindowHeight == height)
        {
            return;
        }

        WindowHeight = height;
        OnChanged();
    }

    /// <summary>The pane content shown at a position.</summary>
    public PaneState PaneAt(PaneSide side) => side == PaneSide.Left ? Workspace.Left : Workspace.Right;

    private void OnChanged() => Changed?.Invoke(this, EventArgs.Empty);
}
