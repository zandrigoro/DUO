using Duo.Core.Layout;
using Duo.Core.Model;

namespace Duo.Tests;

public class LayoutPolicyTests
{
    [Fact]
    public void MinimumWindowSize_Is780x560_AndTwoPanesFitSideBySide()
    {
        Assert.Equal(780, LayoutPolicy.MinWindowWidth);
        Assert.Equal(560, LayoutPolicy.MinWindowHeight);
        Assert.True(2 * LayoutPolicy.MinPaneWidth <= LayoutPolicy.MinWindowWidth);
    }
}

public class WindowLayoutStateTests
{
    private static WindowLayoutState NewState()
    {
        var workspace = new Workspace { Name = "w" };
        workspace.Left.TabSets.Add(new TabSet { Name = "left set", Tabs = [new Tab(Folder("a"))] });
        workspace.Right.TabSets.Add(new TabSet { Name = "right set", Tabs = [new Tab(Folder("b")), new Tab(Folder("c"))], ActiveTabIndex = 1 });
        return new WindowLayoutState(workspace);
    }

    private static FolderTarget Folder(string name) => new() { Path = Path.Combine(Path.GetTempPath(), name) };

    [Fact]
    public void Defaults_SideBySide_LeftActive_SystemTheme()
    {
        WindowLayoutState state = NewState();
        Assert.Equal(PaneLayoutMode.SideBySide, state.ChosenMode);
        Assert.Equal(PaneSide.Left, state.ActivePane);
        Assert.Equal(ThemeChoice.System, state.Theme);
    }

    [Fact]
    public void CycleMode_GoesSideBySide_Stacked_One_SideBySide()
    {
        WindowLayoutState state = NewState();
        var seen = new List<PaneLayoutMode> { state.ChosenMode };
        for (int i = 0; i < 3; i++)
        {
            state.CycleMode();
            seen.Add(state.ChosenMode);
        }

        Assert.Equal([PaneLayoutMode.SideBySide, PaneLayoutMode.Stacked, PaneLayoutMode.One, PaneLayoutMode.SideBySide], seen);
    }

    [Theory]
    [InlineData(0, PaneLayoutMode.SideBySide)]
    [InlineData(1, PaneLayoutMode.Stacked)]
    [InlineData(2, PaneLayoutMode.One)]
    public void ShownMode_IsAlwaysTheChosenMode(int cycles, PaneLayoutMode expected)
    {
        // DECISIONS 2026-12-06: no automatic pane mode switch by window size.
        // The state has no window size input at all, so the shown mode can only be the chosen one.
        WindowLayoutState state = NewState();
        for (int i = 0; i < cycles; i++)
        {
            state.CycleMode();
        }

        Assert.Equal(expected, state.ChosenMode);
        Assert.Null(typeof(WindowLayoutState).GetProperty("EffectiveMode"));
        Assert.Null(typeof(WindowLayoutState).GetMethod("SetWindowHeight"));
    }

    [Fact]
    public void Swap_ExchangesPaneContent_KeepsActivePosition()
    {
        WindowLayoutState state = NewState();
        state.SetActivePane(PaneSide.Right);
        PaneState left = state.Workspace.Left;
        PaneState right = state.Workspace.Right;
        ViewState rightView = right.TabSets[0].Tabs[1].View;

        state.SwapPanes();

        Assert.Same(right, state.Workspace.Left);
        Assert.Same(left, state.Workspace.Right);
        Assert.Same(right, state.PaneAt(PaneSide.Left));
        Assert.Equal("right set", state.Workspace.Left.TabSets[0].Name);
        Assert.Equal(1, state.Workspace.Left.TabSets[0].ActiveTabIndex);
        Assert.Same(rightView, state.Workspace.Left.TabSets[0].Tabs[1].View);
        Assert.Equal("left set", state.Workspace.Right.TabSets[0].Name);
        Assert.Equal(PaneSide.Right, state.ActivePane);
    }

    [Fact]
    public void SwapTwice_RestoresOriginal()
    {
        WindowLayoutState state = NewState();
        PaneState left = state.Workspace.Left;
        state.SwapPanes();
        state.SwapPanes();
        Assert.Same(left, state.Workspace.Left);
    }

    [Fact]
    public void SwappedWorkspace_SurvivesJsonRoundTrip()
    {
        WindowLayoutState state = NewState();
        state.SwapPanes();

        Workspace back = ModelJson.Deserialize<Workspace>(ModelJson.Serialize(state.Workspace))!;

        Assert.Equal("right set", back.Left.TabSets[0].Name);
        Assert.Equal("left set", back.Right.TabSets[0].Name);
    }

    [Fact]
    public void Changes_RaiseChanged()
    {
        WindowLayoutState state = NewState();
        int count = 0;
        state.Changed += (_, _) => count++;

        state.CycleMode();
        state.SwapPanes();
        state.SetActivePane(PaneSide.Right);
        state.SetTheme(ThemeChoice.Dark);
        Assert.Equal(4, count);

        state.SetActivePane(PaneSide.Right);
        state.SetTheme(ThemeChoice.Dark);
        Assert.Equal(4, count);
    }
}
