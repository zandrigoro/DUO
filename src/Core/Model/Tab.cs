using System.Text.Json.Serialization;
using Duo.Core.Targets;

namespace Duo.Core.Model;

/// <summary>
/// A tab: one target plus how it is shown. Owned by its <see cref="TabSet"/>.
/// History and availability live in memory only and are not serialized.
/// </summary>
public sealed class Tab
{
    [JsonConstructor]
    public Tab(Guid id, Target target, ViewState view)
    {
        ArgumentNullException.ThrowIfNull(target);
        ArgumentNullException.ThrowIfNull(view);
        Id = id;
        Target = target;
        View = view;
        History = new TabHistory(target);
    }

    public Tab(Target target)
        : this(Guid.NewGuid(), target, new ViewState())
    {
    }

    public Guid Id { get; }

    public Target Target { get; private set; }

    public ViewState View { get; set; }

    [JsonIgnore]
    public TargetAvailability Availability { get; private set; } = TargetAvailability.Available;

    /// <summary>Back/forward history of targets. In memory only, not saved between runs.</summary>
    [JsonIgnore]
    public TabHistory History { get; }

    /// <summary>Shows another target in this tab and records it in the history.</summary>
    /// <exception cref="ArgumentException">The target is external: external targets are launched, they do not change the pane.</exception>
    public void Navigate(Target target)
    {
        ArgumentNullException.ThrowIfNull(target);
        if (target.IsExternal)
        {
            throw new ArgumentException("External targets are launched, not navigated to.", nameof(target));
        }

        History.Navigate(target);
        SetTarget(target);
    }

    /// <summary>Goes back in the history. Returns false if there is nothing to go back to.</summary>
    public bool GoBack()
    {
        Target? target = History.Back();
        if (target is null)
        {
            return false;
        }

        SetTarget(target);
        return true;
    }

    /// <summary>Goes forward in the history. Returns false if there is nothing to go forward to.</summary>
    public bool GoForward()
    {
        Target? target = History.Forward();
        if (target is null)
        {
            return false;
        }

        SetTarget(target);
        return true;
    }

    /// <summary>Marks the target as unavailable. Target and view state stay as they are.</summary>
    public void MarkUnavailable(UnavailableReason reason) => Availability = TargetAvailability.Unavailable(reason);

    public void MarkAvailable() => Availability = TargetAvailability.Available;

    private void SetTarget(Target target)
    {
        Target = target;
        Availability = TargetAvailability.Available;
    }
}
