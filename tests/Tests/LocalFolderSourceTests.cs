using Duo.Core.Folders;
using Duo.Core.Model;

namespace Duo.Tests;

public class LocalFolderSourceTests
{
    private static LocalFolderSource Source(string path) => new(new FolderTarget { Path = path });

    [Fact]
    public async Task Read_ListsFilesAndFolders()
    {
        using var temp = new TempDirectory();
        await File.WriteAllTextAsync(Path.Combine(temp.Path, "a.txt"), "hello");
        await File.WriteAllBytesAsync(Path.Combine(temp.Path, "файл.bin"), new byte[10]);
        Directory.CreateDirectory(Path.Combine(temp.Path, "sub"));

        FolderReadResult result = await Source(temp.Path).ReadAsync(CancellationToken.None);

        Assert.True(result.IsAvailable);
        Assert.Equal(["a.txt", "sub", "файл.bin"], result.Items.Select(i => i.Name).Order(StringComparer.Ordinal));
        FolderItem a = result.Items.Single(i => i.Name == "a.txt");
        Assert.False(a.IsFolder);
        Assert.Equal(5, a.Size);
        Assert.NotNull(a.LastWriteTimeUtc);
        FolderItem sub = result.Items.Single(i => i.Name == "sub");
        Assert.True(sub.IsFolder);
        Assert.Null(sub.Size);
        Assert.Equal(10, result.Items.Single(i => i.Name == "файл.bin").Size);
    }

    [Fact]
    public async Task Read_EmptyFolder_IsAvailableAndEmpty()
    {
        using var temp = new TempDirectory();
        FolderReadResult result = await Source(temp.Path).ReadAsync(CancellationToken.None);
        Assert.True(result.IsAvailable);
        Assert.Empty(result.Items);
    }

    [Fact]
    public async Task Refresh_SeesChanges()
    {
        using var temp = new TempDirectory();
        LocalFolderSource source = Source(temp.Path);
        Assert.Empty((await source.ReadAsync(CancellationToken.None)).Items);

        await File.WriteAllTextAsync(Path.Combine(temp.Path, "new.txt"), "x");
        FolderReadResult result = await source.RefreshAsync(CancellationToken.None);

        Assert.Equal("new.txt", Assert.Single(result.Items).Name);
    }

    [Fact]
    public async Task MissingFolder_IsUnavailable_NotAnException()
    {
        using var temp = new TempDirectory();
        FolderReadResult result = await Source(Path.Combine(temp.Path, "missing")).ReadAsync(CancellationToken.None);

        Assert.False(result.IsAvailable);
        Assert.Equal(UnavailableReason.NotFound, result.UnavailableReason);
        Assert.Empty(result.Items);
    }

    [Fact]
    public async Task FolderDeletedBetweenReads_IsUnavailable()
    {
        var temp = new TempDirectory();
        LocalFolderSource source = Source(temp.Path);
        Assert.True((await source.ReadAsync(CancellationToken.None)).IsAvailable);

        temp.Dispose();
        FolderReadResult result = await source.RefreshAsync(CancellationToken.None);

        Assert.Equal(UnavailableReason.NotFound, result.UnavailableReason);
    }

    [Fact]
    public async Task Read_IsCancellable()
    {
        using var temp = new TempDirectory();
        for (int i = 0; i < 100; i++)
        {
            await File.WriteAllTextAsync(Path.Combine(temp.Path, $"f{i}.txt"), "");
        }

        using var cts = new CancellationTokenSource();
        await cts.CancelAsync();

        await Assert.ThrowsAnyAsync<OperationCanceledException>(() => Source(temp.Path).ReadAsync(cts.Token));
        await Assert.ThrowsAnyAsync<OperationCanceledException>(() => Source(temp.Path).RefreshAsync(cts.Token));
    }

    [Fact]
    public void Capabilities_AllowChanges()
    {
        using var temp = new TempDirectory();
        Assert.Equal(FolderCapabilities.All, Source(temp.Path).Capabilities);
        Assert.True(Source(temp.Path).Capabilities.HasFlag(FolderCapabilities.Create));
    }

    [Fact]
    public void Registry_OpensLocalFolders_AndNothingElseYet()
    {
        FolderSourceRegistry registry = FolderSourceRegistry.CreateDefault();
        var folder = new FolderTarget { Path = Path.GetTempPath() };

        IFolderSource? source = registry.TryOpen(folder);

        Assert.IsType<LocalFolderSource>(source);
        Assert.Same(folder, source.Target);
        Assert.Null(registry.TryOpen(new SearchTarget { RootPath = Path.GetTempPath(), Query = "x" }));
        Assert.Null(registry.TryOpen(new CollectionTarget { CollectionId = Guid.NewGuid() }));
    }

    [Fact]
    public async Task Registry_AcceptsNewSourceKinds()
    {
        var registry = new FolderSourceRegistry();
        registry.Register(new FakeCollectionProvider());

        IFolderSource source = registry.TryOpen(new CollectionTarget { CollectionId = Guid.NewGuid() })!;
        FolderReadResult result = await source.ReadAsync(CancellationToken.None);

        Assert.Equal("item", Assert.Single(result.Items).Name);
        Assert.Equal(FolderCapabilities.None, source.Capabilities);
    }

    private sealed class FakeCollectionProvider : IFolderSourceProvider
    {
        public bool CanOpen(Target target) => target is CollectionTarget;

        public IFolderSource Open(Target target) => new FakeSource(target);
    }

    private sealed class FakeSource(Target target) : IFolderSource
    {
        public Target Target { get; } = target;

        public FolderCapabilities Capabilities => FolderCapabilities.None;

        public Task<FolderReadResult> ReadAsync(CancellationToken cancellationToken) =>
            Task.FromResult(FolderReadResult.Available([new FolderItem { Name = "item" }]));

        public Task<FolderReadResult> RefreshAsync(CancellationToken cancellationToken) => ReadAsync(cancellationToken);
    }
}
