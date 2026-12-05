namespace Duo.Core.Layout;

/// <summary>How the two panes are placed in the window.</summary>
public enum PaneLayoutMode
{
    /// <summary>Left and right pane next to each other.</summary>
    SideBySide,

    /// <summary>One pane above the other.</summary>
    Stacked,

    /// <summary>Only the active pane is shown.</summary>
    One,
}
