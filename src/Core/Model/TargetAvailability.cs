namespace Duo.Core.Model;

/// <summary>Why a target cannot be shown right now.</summary>
public enum UnavailableReason
{
    NotFound,
    AccessDenied,
    DeviceNotReady,
    Offline,
    IoError,
}

/// <summary>What the user can do on an unavailable target. Shown inline in the pane, never as a dialog.</summary>
public enum UnavailableAction
{
    Retry,
    Find,
    Up,
}

/// <summary>
/// Whether a tab's target can be shown. An unavailable target does not destroy the tab:
/// the tab keeps its target and view state, and the pane offers <see cref="Actions"/>.
/// </summary>
public sealed class TargetAvailability
{
    private static readonly IReadOnlyList<UnavailableAction> _unavailableActions =
        [UnavailableAction.Retry, UnavailableAction.Find, UnavailableAction.Up];

    private TargetAvailability(UnavailableReason? reason, IReadOnlyList<UnavailableAction> actions)
    {
        Reason = reason;
        Actions = actions;
    }

    public static TargetAvailability Available { get; } = new(null, []);

    public bool IsAvailable => Reason is null;

    public UnavailableReason? Reason { get; }

    /// <summary>Retry, Find, Up when unavailable; empty when available.</summary>
    public IReadOnlyList<UnavailableAction> Actions { get; }

    public static TargetAvailability Unavailable(UnavailableReason reason) => new(reason, _unavailableActions);
}
