using System.Runtime.Versioning;
using Duo.Core.Platform;

namespace Duo.Tests;

public class PlatformServicesTests
{
    private static readonly PlatformServices _platform = PlatformServices.CreateForCurrentOs();

    [Fact]
    public void DetectsCurrentOs()
    {
        PlatformOs expected = OperatingSystem.IsWindows() ? PlatformOs.Windows
            : OperatingSystem.IsMacOS() ? PlatformOs.MacOS
            : PlatformOs.Linux;
        Assert.Equal(expected, _platform.Os);
    }

    [Fact]
    public void Volumes_AreListed_AndTheSystemVolumeIsReady()
    {
        IReadOnlyList<VolumeInfo> volumes = _platform.Volumes.GetVolumes();

        Assert.NotEmpty(volumes);
        string systemRoot = Path.GetPathRoot(Environment.SystemDirectory) is { Length: > 0 } root ? root : "/";
        VolumeInfo system = Assert.Single(volumes, v => v.RootPath == systemRoot);
        Assert.True(system.IsReady);
        Assert.True(system.TotalBytes > 0);
        Assert.NotNull(system.FreeBytes);
    }

    [Fact]
    public void Attributes_OfFileAndFolder()
    {
        using var temp = new TempDirectory();
        string file = Path.Combine(temp.Path, "a.txt");
        File.WriteAllText(file, "x");

        FileAttributesInfo? fileInfo = _platform.FileAttributes.GetAttributes(file);
        FileAttributesInfo? dirInfo = _platform.FileAttributes.GetAttributes(temp.Path);

        Assert.NotNull(fileInfo);
        Assert.False(fileInfo.IsDirectory);
        Assert.False(fileInfo.IsHidden);
        Assert.False(fileInfo.IsSymbolicLink);
        Assert.NotNull(dirInfo);
        Assert.True(dirInfo.IsDirectory);
        Assert.Null(_platform.FileAttributes.GetAttributes(Path.Combine(temp.Path, "missing")));
    }

    [WindowsFact]
    public void Windows_ReadOnlyAndHiddenAttributes()
    {
        using var temp = new TempDirectory();
        string file = Path.Combine(temp.Path, "a.txt");
        File.WriteAllText(file, "x");
        File.SetAttributes(file, FileAttributes.ReadOnly | FileAttributes.Hidden);
        try
        {
            FileAttributesInfo info = _platform.FileAttributes.GetAttributes(file)!;
            Assert.True(info.IsReadOnly);
            Assert.True(info.IsHidden);
            Assert.Null(info.UnixMode);
        }
        finally
        {
            File.SetAttributes(file, FileAttributes.Normal);
        }
    }

    [UnixFact]
    [UnsupportedOSPlatform("windows")]
    public void Unix_DotFileIsHidden_AndModeIsReported()
    {
        using var temp = new TempDirectory();
        string file = Path.Combine(temp.Path, ".hidden");
        File.WriteAllText(file, "x");
        File.SetUnixFileMode(file, UnixFileMode.UserRead | UnixFileMode.UserWrite);

        FileAttributesInfo info = _platform.FileAttributes.GetAttributes(file)!;

        Assert.True(info.IsHidden);
        Assert.Equal(UnixFileMode.UserRead | UnixFileMode.UserWrite, info.UnixMode);
    }

    [Fact]
    public async Task NotImplementedFeatures_SayNotImplementedYet()
    {
        string path = Path.GetTempPath();
        var errors = new List<PlatformFeatureNotImplementedException>
        {
            await Assert.ThrowsAsync<PlatformFeatureNotImplementedException>(() => _platform.Trash.MoveToTrashAsync(path, default)),
            await Assert.ThrowsAsync<PlatformFeatureNotImplementedException>(() => _platform.DefaultAppLauncher.OpenAsync(path, default)),
            await Assert.ThrowsAsync<PlatformFeatureNotImplementedException>(() => _platform.FileIcons.GetIconPngAsync(path, 16, default)),
            await Assert.ThrowsAsync<PlatformFeatureNotImplementedException>(() => _platform.Credentials.SaveAsync("k", "v", default)),
            await Assert.ThrowsAsync<PlatformFeatureNotImplementedException>(() => _platform.Credentials.ReadAsync("k", default)),
            await Assert.ThrowsAsync<PlatformFeatureNotImplementedException>(() => _platform.Credentials.DeleteAsync("k", default)),
            Assert.Throws<PlatformFeatureNotImplementedException>(() => _platform.FileIdentity.GetIdentity(path)),
            Assert.Throws<PlatformFeatureNotImplementedException>(() => _platform.CloudFileState.GetState(path)),
            await Assert.ThrowsAsync<PlatformFeatureNotImplementedException>(() => _platform.Shell.ShowContextMenuAsync([path], 0, 0, default)),
        };

        Assert.All(errors, e =>
        {
            Assert.Contains("not implemented yet", e.Message);
            Assert.Equal(_platform.Os, e.Os);
        });
    }

    [Theory]
    [InlineData(PlatformOs.Windows)]
    [InlineData(PlatformOs.MacOS)]
    [InlineData(PlatformOs.Linux)]
    public void EachOs_HasItsOwnStubSet(PlatformOs os)
    {
        PlatformServices services = PlatformServices.Create(os);

        var error = Assert.Throws<PlatformFeatureNotImplementedException>(() => services.CloudFileState.GetState("x"));

        Assert.Equal(os, services.Os);
        Assert.Equal(os, error.Os);
        Assert.Contains(os.ToString(), error.Message);
    }
}
