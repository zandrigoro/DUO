using Duo.Core.Model;

namespace Duo.Core.Targets;

/// <summary>
/// Back/forward history of one tab, over targets (not only paths). In memory only.
/// A new navigation removes the forward entries. Navigating to the current target again adds nothing.
/// </summary>
public sealed class TabHistory
{
    private readonly List<Target> _entries = [];
    private readonly IEqualityComparer<Target> _comparer;
    private int _index;

    public TabHistory(Target initial, IEqualityComparer<Target>? comparer = null)
    {
        ArgumentNullException.ThrowIfNull(initial);
        _comparer = comparer ?? TargetComparer.Default;
        _entries.Add(initial);
    }

    public Target Current => _entries[_index];

    public bool CanGoBack => _index > 0;

    public bool CanGoForward => _index < _entries.Count - 1;

    public IReadOnlyList<Target> BackEntries => _entries.GetRange(0, _index);

    public IReadOnlyList<Target> ForwardEntries => _entries.GetRange(_index + 1, _entries.Count - _index - 1);

    public void Navigate(Target target)
    {
        ArgumentNullException.ThrowIfNull(target);
        if (_comparer.Equals(Current, target))
        {
            return;
        }

        _entries.RemoveRange(_index + 1, _entries.Count - _index - 1);
        _entries.Add(target);
        _index = _entries.Count - 1;
    }

    /// <summary>Moves back one entry. Returns the new current target, or null if there is nothing to go back to.</summary>
    public Target? Back()
    {
        if (!CanGoBack)
        {
            return null;
        }

        _index--;
        return Current;
    }

    /// <summary>Moves forward one entry. Returns the new current target, or null if there is nothing to go forward to.</summary>
    public Target? Forward()
    {
        if (!CanGoForward)
        {
            return null;
        }

        _index++;
        return Current;
    }
}
