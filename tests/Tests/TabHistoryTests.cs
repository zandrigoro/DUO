using Duo.Core.Model;
using Duo.Core.Targets;

namespace Duo.Tests;

public class TabHistoryTests
{
    private static FolderTarget Folder(string name) => new() { Path = Path.Combine(Path.GetTempPath(), name) };

    [Fact]
    public void New_HasNoBackOrForward()
    {
        var history = new TabHistory(Folder("a"));
        Assert.False(history.CanGoBack);
        Assert.False(history.CanGoForward);
        Assert.Null(history.Back());
        Assert.Null(history.Forward());
    }

    [Fact]
    public void BackAndForward_MoveOverTargets()
    {
        FolderTarget a = Folder("a"), b = Folder("b"), c = Folder("c");
        var history = new TabHistory(a);
        history.Navigate(b);
        history.Navigate(c);

        Assert.Same(b, history.Back());
        Assert.Same(a, history.Back());
        Assert.Null(history.Back());
        Assert.Same(b, history.Forward());
        Assert.Same(c, history.Forward());
        Assert.Null(history.Forward());
    }

    [Fact]
    public void NewNavigation_ClearsForwardEntries()
    {
        FolderTarget a = Folder("a"), b = Folder("b"), c = Folder("c"), d = Folder("d");
        var history = new TabHistory(a);
        history.Navigate(b);
        history.Navigate(c);
        history.Back();
        history.Back();

        history.Navigate(d);

        Assert.False(history.CanGoForward);
        Assert.Empty(history.ForwardEntries);
        Assert.Same(d, history.Current);
        Assert.Equal([a], history.BackEntries);
    }

    [Fact]
    public void NavigatingToCurrentTarget_AddsNoEntry()
    {
        var history = new TabHistory(Folder("a"));
        history.Navigate(new FolderTarget { Path = Folder("a").Path + Path.DirectorySeparatorChar });
        Assert.False(history.CanGoBack);
    }

    [Fact]
    public void History_HoldsAnyTargetKind()
    {
        FolderTarget folder = Folder("a");
        var search = new SearchTarget { RootPath = folder.Path, Query = "x" };
        var history = new TabHistory(folder);
        history.Navigate(search);

        Assert.Same(folder, history.Back());
        Assert.Same(search, history.Forward());
    }
}
