namespace Duo.Core.Layout;

/// <summary>
/// Size limits and the pane mode cycle. Pure: no state, no UI.
/// The shown pane mode is always the mode the user chose; the window size never changes it
/// (SPEC section 5, DECISIONS 2026-12-05 minimum window 780x560, 2026-12-06 no automatic pane mode switch).
/// </summary>
public static class LayoutPolicy
{
    /// <summary>Minimum window width in device-independent pixels.</summary>
    public const double MinWindowWidth = 780;

    /// <summary>Minimum window height in device-independent pixels.</summary>
    public const double MinWindowHeight = 560;

    /// <summary>Minimum width of one pane.</summary>
    public const double MinPaneWidth = 380;

    /// <summary>The next mode in the cycle: side by side -> stacked -> one -> side by side.</summary>
    public static PaneLayoutMode Next(PaneLayoutMode mode) => mode switch
    {
        PaneLayoutMode.SideBySide => PaneLayoutMode.Stacked,
        PaneLayoutMode.Stacked => PaneLayoutMode.One,
        _ => PaneLayoutMode.SideBySide,
    };
}
