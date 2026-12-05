namespace Duo.Core.Model;

/// <summary>How the list of a pane is shown.</summary>
public enum ViewMode
{
    Table,
    Icons,
}

/// <summary>Sort order: a column id and a direction.</summary>
public sealed record SortSpec
{
    public string ColumnId { get; init; } = ColumnIds.Name;

    public bool Descending { get; init; }
}

/// <summary>Well-known column ids. Column ids are data, not UI strings.</summary>
public static class ColumnIds
{
    public const string Name = "name";
    public const string Size = "size";
    public const string Modified = "modified";
    public const string Type = "type";
}

/// <summary>One column: id, width in device-independent pixels, visible or not.</summary>
public sealed record ColumnState
{
    public required string ColumnId { get; init; }

    public double Width { get; init; }

    public bool Visible { get; init; } = true;
}

/// <summary>Tree next to the list: shown or not, its width, expanded nodes.</summary>
public sealed record TreeState
{
    public bool Visible { get; init; }

    public double Width { get; init; }

    public IReadOnlyList<string> ExpandedPaths { get; init; } = [];
}

/// <summary>
/// How a target is shown in a tab: mode, sorting, columns, scroll, selection, tree. Plain data, no UI types.
/// Immutable: change it with <c>with</c>.
/// </summary>
public sealed record ViewState
{
    public ViewMode Mode { get; init; } = ViewMode.Table;

    public SortSpec Sort { get; init; } = new();

    public IReadOnlyList<ColumnState> Columns { get; init; } = [];

    /// <summary>Vertical scroll offset of the list, in device-independent pixels.</summary>
    public double ScrollOffset { get; init; }

    /// <summary>Names of the selected items (names inside the target, not full paths).</summary>
    public IReadOnlyList<string> SelectedNames { get; init; } = [];

    /// <summary>Name of the item with the keyboard focus, if any.</summary>
    public string? FocusedName { get; init; }

    public TreeState Tree { get; init; } = new();
}
