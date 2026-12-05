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

    /// <summary>The mode the user chose. It is also the mode shown: the window size never changes it.</summary>
    public PaneLayoutMode ChosenMode { get; private set; } = PaneLayoutMode.SideBySide;

    public PaneSide ActivePane { get; private set; } = PaneSide.Left;

    public ThemeChoice Theme { get; private set; } = ThemeChoice.System;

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

    /// <summary>The pane content shown at a position.</summary>
    public PaneState PaneAt(PaneSide side) => side == PaneSide.Left ? Workspace.Left : Workspace.Right;

    private void OnChanged() => Changed?.Invoke(this, EventArgs.Empty);
}
