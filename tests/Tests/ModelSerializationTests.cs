using System.Text.Json.Nodes;
using Duo.Core.Model;

namespace Duo.Tests;

public class ModelSerializationTests
{
    public static TheoryData<TargetKind> AllKinds => new(Enum.GetValues<TargetKind>());

    [Theory]
    [MemberData(nameof(AllKinds))]
    public void Tab_RoundTrips_ForEveryTargetKind(TargetKind kind)
    {
        var tab = new Tab(Guid.NewGuid(), Samples.Target(kind), Samples.View());

        string json = ModelJson.Serialize(tab);
        Tab? back = ModelJson.Deserialize<Tab>(json);

        Assert.NotNull(back);
        Assert.Equal(tab.Id, back.Id);
        Assert.Equal(kind, back.Target.Kind);
        Assert.IsType(tab.Target.GetType(), back.Target);
        Assert.Equal(json, ModelJson.Serialize(back));
    }

    [Theory]
    [MemberData(nameof(AllKinds))]
    public void Target_IsStoredAsTypedKindAndProperties(TargetKind kind)
    {
        JsonNode? node = JsonNode.Parse(ModelJson.Serialize<Target>(Samples.Target(kind)));

        Assert.NotNull(node);
        Assert.Equal(kind.ToString().ToLowerInvariant(), (string?)node["kind"]);
        Assert.True(node.AsObject().Count > 1, "Parameters must be separate JSON properties.");
    }

    [Fact]
    public void Target_ParametersAreTypedProperties()
    {
        var search = (SearchTarget)ModelJson.Deserialize<Target>(
            """{"kind":"search","rootPath":"/home/user","query":"*.txt"}""")!;

        Assert.Equal("/home/user", search.RootPath);
        Assert.Equal("*.txt", search.Query);
    }

    [Fact]
    public void Workspace_RoundTrips()
    {
        var workspace = new Workspace { Name = "Main" };
        workspace.Left.TabSets.Add(new TabSet
        {
            Name = "Work",
            Tabs =
            [
                new Tab(Guid.NewGuid(), Samples.Target(TargetKind.Folder), Samples.View()),
                new Tab(Samples.Target(TargetKind.Url)),
            ],
            ActiveTabIndex = 1,
        });
        workspace.Right.TabSets.Add(new TabSet { Name = "Default", Tabs = [new Tab(Samples.Target(TargetKind.Search))] });

        string json = ModelJson.Serialize(workspace);
        Workspace? back = ModelJson.Deserialize<Workspace>(json);

        Assert.NotNull(back);
        Assert.Equal(json, ModelJson.Serialize(back));
        Assert.Equal(2, back.Left.TabSets[0].Tabs.Count);
        Assert.Equal(1, back.Left.TabSets[0].ActiveTabIndex);
        Assert.Equal(TargetKind.Url, back.Left.TabSets[0].Tabs[1].Target.Kind);
        Assert.Equal(TargetKind.Search, back.Right.TabSets[0].Tabs[0].Target.Kind);
    }

    [Fact]
    public void ExternalKinds_AreExternal()
    {
        Assert.False(Samples.Target(TargetKind.Folder).IsExternal);
        Assert.False(Samples.Target(TargetKind.Search).IsExternal);
        Assert.False(Samples.Target(TargetKind.Collection).IsExternal);
        Assert.True(Samples.Target(TargetKind.File).IsExternal);
        Assert.True(Samples.Target(TargetKind.Application).IsExternal);
        Assert.True(Samples.Target(TargetKind.Url).IsExternal);
    }
}

internal static class Samples
{
    private static readonly string _root = Path.GetTempPath();

    public static Target Target(TargetKind kind) => kind switch
    {
        TargetKind.Folder => new FolderTarget { Path = Path.Combine(_root, "Папка з файлами") },
        TargetKind.Search => new SearchTarget { RootPath = _root, Query = "report *.pdf" },
        TargetKind.Collection => new CollectionTarget { CollectionId = Guid.Parse("8b1f3c55-1d1a-4c39-9a8e-2b6a0f3e7d11") },
        TargetKind.File => new FileTarget { Path = Path.Combine(_root, "notes.txt") },
        TargetKind.Application => new ApplicationTarget { Path = Path.Combine(_root, "tool"), Arguments = "--flag \"a b\"" },
        TargetKind.Url => new UrlTarget { Url = "https://example.org/a?b=c#d" },
        _ => throw new ArgumentOutOfRangeException(nameof(kind)),
    };

    public static ViewState View() => new()
    {
        Mode = ViewMode.Icons,
        Sort = new SortSpec { ColumnId = ColumnIds.Size, Descending = true },
        Columns =
        [
            new ColumnState { ColumnId = ColumnIds.Name, Width = 240 },
            new ColumnState { ColumnId = ColumnIds.Size, Width = 90, Visible = false },
        ],
        ScrollOffset = 1234.5,
        SelectedNames = ["a.txt", "b.txt"],
        FocusedName = "b.txt",
        Tree = new TreeState { Visible = true, Width = 200, ExpandedPaths = [_root] },
    };
}
