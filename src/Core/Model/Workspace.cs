namespace Duo.Core.Model;

/// <summary>A named group of tabs of one pane.</summary>
public sealed class TabSet
{
    public Guid Id { get; init; } = Guid.NewGuid();

    public required string Name { get; set; }

    public List<Tab> Tabs { get; init; } = [];

    public int ActiveTabIndex { get; set; }
}

/// <summary>The tab sets of one pane and which of them is active.</summary>
public sealed class PaneState
{
    public List<TabSet> TabSets { get; init; } = [];

    public int ActiveTabSetIndex { get; set; }
}

/// <summary>Top level of the hierarchy: workspace -> tab set -> tab -> target.</summary>
public sealed class Workspace
{
    public Guid Id { get; init; } = Guid.NewGuid();

    public required string Name { get; set; }

    public PaneState Left { get; init; } = new();

    public PaneState Right { get; init; } = new();
}
