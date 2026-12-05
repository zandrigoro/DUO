using Duo.Core.Model;

namespace Duo.Tests;

public class TabTests
{
    private static FolderTarget Folder(string name) => new() { Path = Path.Combine(Path.GetTempPath(), name) };

    [Fact]
    public void UnavailableTarget_KeepsTargetAndViewState_AndOffersActions()
    {
        FolderTarget target = Folder("gone");
        ViewState view = Samples.View();
        var tab = new Tab(Guid.NewGuid(), target, view);

        tab.MarkUnavailable(UnavailableReason.NotFound);

        Assert.Same(target, tab.Target);
        Assert.Same(view, tab.View);
        Assert.Equal(Samples.View().ScrollOffset, tab.View.ScrollOffset);
        Assert.False(tab.Availability.IsAvailable);
        Assert.Equal(UnavailableReason.NotFound, tab.Availability.Reason);
        Assert.Equal([UnavailableAction.Retry, UnavailableAction.Find, UnavailableAction.Up], tab.Availability.Actions);
    }

    [Fact]
    public void Available_HasNoActions()
    {
        var tab = new Tab(Folder("a"));
        Assert.True(tab.Availability.IsAvailable);
        Assert.Empty(tab.Availability.Actions);
    }

    [Fact]
    public void RetrySucceeding_MarksAvailable_ViewStateStillKept()
    {
        ViewState view = Samples.View();
        var tab = new Tab(Guid.NewGuid(), Folder("a"), view);
        tab.MarkUnavailable(UnavailableReason.DeviceNotReady);

        tab.MarkAvailable();

        Assert.True(tab.Availability.IsAvailable);
        Assert.Same(view, tab.View);
    }

    [Fact]
    public void Availability_IsNotSerialized()
    {
        var tab = new Tab(Folder("a"));
        tab.MarkUnavailable(UnavailableReason.NotFound);

        Tab back = ModelJson.Deserialize<Tab>(ModelJson.Serialize(tab))!;

        Assert.True(back.Availability.IsAvailable);
    }

    [Fact]
    public void Navigate_UsesHistory_AndResetsAvailability()
    {
        FolderTarget a = Folder("a"), b = Folder("b");
        var tab = new Tab(a);
        tab.MarkUnavailable(UnavailableReason.NotFound);

        tab.Navigate(b);
        Assert.Same(b, tab.Target);
        Assert.True(tab.Availability.IsAvailable);

        Assert.True(tab.GoBack());
        Assert.Same(a, tab.Target);
        Assert.True(tab.GoForward());
        Assert.Same(b, tab.Target);
        Assert.False(tab.GoForward());
    }

    [Fact]
    public void Navigate_ToExternalTarget_IsRejected()
    {
        var tab = new Tab(Folder("a"));
        Assert.Throws<ArgumentException>(() => tab.Navigate(new UrlTarget { Url = "https://example.org" }));
    }

    [Fact]
    public void History_IsNotSerialized()
    {
        var tab = new Tab(Folder("a"));
        tab.Navigate(Folder("b"));

        Tab back = ModelJson.Deserialize<Tab>(ModelJson.Serialize(tab))!;

        Assert.False(back.History.CanGoBack);
        Assert.Equal(Folder("b").Path, ((FolderTarget)back.Target).Path);
    }
}
