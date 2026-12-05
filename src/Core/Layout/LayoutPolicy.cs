namespace Duo.Core.Layout;

/// <summary>
/// Decides which pane mode is actually shown. Pure: no state, no UI.
/// SPEC section 5 and DECISIONS 2026-12-05 (minimum window 780x560).
/// </summary>
public static class LayoutPolicy
{
    /// <summary>Minimum window width in device-independent pixels.</summary>
    public const double MinWindowWidth = 780;

    /// <summary>Minimum window height in device-independent pixels.</summary>
    public const double MinWindowHeight = 560;

    /// <summary>Minimum width of one pane.</summary>
    public const double MinPaneWidth = 380;

    /// <summary>A window lower than this shows one pane automatically.</summary>
    public const double OnePaneBelowHeight = 760;

    /// <summary>
    /// The mode to show for the mode the user chose and the current window height.
    /// The chosen mode itself is never changed here, so it returns when the window grows back.
    /// </summary>
    /// <param name="chosen">The mode the user chose.</param>
    /// <param name="windowHeight">Height of the window content area, or null when not known yet.</param>
    public static PaneLayoutMode EffectiveMode(PaneLayoutMode chosen, double? windowHeight)
    {
        if (windowHeight is double height && height < OnePaneBelowHeight)
        {
            return PaneLayoutMode.One;
        }

        return chosen;
    }

    /// <summary>The next mode in the cycle: side by side -> stacked -> one -> side by side.</summary>
    public static PaneLayoutMode Next(PaneLayoutMode mode) => mode switch
    {
        PaneLayoutMode.SideBySide => PaneLayoutMode.Stacked,
        PaneLayoutMode.Stacked => PaneLayoutMode.One,
        _ => PaneLayoutMode.SideBySide,
    };
}
