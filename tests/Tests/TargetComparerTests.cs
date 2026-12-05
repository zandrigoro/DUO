using Duo.Core.Model;
using Duo.Core.Targets;

namespace Duo.Tests;

public class TargetComparerTests
{
    private static readonly string _root = Path.GetTempPath();
    private static readonly TargetComparer _sensitive = new(PathCaseRules.AlwaysSensitive, resolveLinks: false);
    private static readonly TargetComparer _insensitive = new(PathCaseRules.AlwaysInsensitive, resolveLinks: false);

    private static FolderTarget Folder(string path) => new() { Path = path };

    private static string P(params string[] parts) => Path.Combine([_root, .. parts]);

    [Fact]
    public void SamePath_IsEqual()
    {
        Assert.True(TargetComparer.Default.Equals(Folder(P("a", "b")), Folder(P("a", "b"))));
    }

    [Fact]
    public void TrailingSeparator_IsIgnored()
    {
        string path = P("a", "b");
        Assert.True(TargetComparer.Default.Equals(Folder(path), Folder(path + Path.DirectorySeparatorChar)));
        Assert.True(TargetComparer.Default.Equals(Folder(path), Folder(path + new string(Path.DirectorySeparatorChar, 3))));
    }

    [Fact]
    public void DotSegments_AreResolved()
    {
        string sep = Path.DirectorySeparatorChar.ToString();
        string withDots = P("a") + sep + "." + sep + "x" + sep + ".." + sep + "b";
        Assert.True(TargetComparer.Default.Equals(Folder(P("a", "b")), Folder(withDots)));
    }

    [Fact]
    public void CaseRule_IsApplied()
    {
        Assert.True(_insensitive.Equals(Folder(P("Docs")), Folder(P("docs"))));
        Assert.False(_sensitive.Equals(Folder(P("Docs")), Folder(P("docs"))));
    }

    [Fact]
    public void Unicode_IsComparedNormalized()
    {
        string composed = "caf\u00e9";
        string decomposed = "cafe\u0301";
        Assert.True(_sensitive.Equals(Folder(P(composed)), Folder(P(decomposed))));
    }

    [Fact]
    public void DifferentKinds_SamePath_AreNotEqual()
    {
        string path = P("x");
        Assert.False(TargetComparer.Default.Equals(Folder(path), new FileTarget { Path = path }));
    }

    [Fact]
    public void Search_ComparesRootAndQuery()
    {
        var a = new SearchTarget { RootPath = P("a"), Query = "q" };
        Assert.True(TargetComparer.Default.Equals(a, new SearchTarget { RootPath = P("a") + Path.DirectorySeparatorChar, Query = "q" }));
        Assert.False(TargetComparer.Default.Equals(a, new SearchTarget { RootPath = P("a"), Query = "Q" }));
    }

    [Fact]
    public void Collection_ComparesId()
    {
        Guid id = Guid.NewGuid();
        Assert.True(TargetComparer.Default.Equals(new CollectionTarget { CollectionId = id }, new CollectionTarget { CollectionId = id }));
        Assert.False(TargetComparer.Default.Equals(new CollectionTarget { CollectionId = id }, new CollectionTarget { CollectionId = Guid.NewGuid() }));
    }

    [Fact]
    public void Application_ComparesPathAndArguments()
    {
        var a = new ApplicationTarget { Path = P("app"), Arguments = "-x" };
        Assert.True(TargetComparer.Default.Equals(a, new ApplicationTarget { Path = P("app"), Arguments = "-x" }));
        Assert.False(TargetComparer.Default.Equals(a, new ApplicationTarget { Path = P("app"), Arguments = "-y" }));
        Assert.True(TargetComparer.Default.Equals(
            new ApplicationTarget { Path = P("app") }, new ApplicationTarget { Path = P("app"), Arguments = "" }));
    }

    [Fact]
    public void Url_SchemeAndHostCaseIgnored_PathCaseKept()
    {
        Assert.True(TargetComparer.Default.Equals(
            new UrlTarget { Url = "HTTPS://Example.ORG/Path" }, new UrlTarget { Url = "https://example.org/Path" }));
        Assert.False(TargetComparer.Default.Equals(
            new UrlTarget { Url = "https://example.org/Path" }, new UrlTarget { Url = "https://example.org/path" }));
    }

    [Fact]
    public void EqualTargets_HaveEqualHashCodes()
    {
        Assert.Equal(
            _insensitive.GetHashCode(Folder(P("Docs"))),
            _insensitive.GetHashCode(Folder(P("docs") + Path.DirectorySeparatorChar)));
        Assert.Equal(
            TargetComparer.Default.GetHashCode(new UrlTarget { Url = "HTTPS://Example.org/a" }),
            TargetComparer.Default.GetHashCode(new UrlTarget { Url = "https://example.org/a" }));
    }

    [Fact]
    public void Null_IsOnlyEqualToNull()
    {
        Assert.True(TargetComparer.Default.Equals(null, null));
        Assert.False(TargetComparer.Default.Equals(Folder(P("a")), null));
    }

    [WindowsFact]
    public void Windows_Default_IsCaseInsensitive_AndAcceptsForwardSlashes()
    {
        Assert.True(TargetComparer.Default.Equals(Folder(@"C:\Users\Public"), Folder(@"c:\users\PUBLIC\")));
        Assert.True(TargetComparer.Default.Equals(Folder(@"C:\Users\Public"), Folder("C:/Users/Public/")));
    }

    [WindowsFact]
    public void Windows_DriveRoot_KeepsItsSeparator()
    {
        Assert.True(TargetComparer.Default.Equals(Folder(@"C:\"), Folder("c:/")));
        Assert.False(TargetComparer.Default.Equals(Folder(@"C:\"), Folder(@"D:\")));
    }

    [LinuxFact]
    public void Linux_Default_IsCaseSensitive()
    {
        Assert.False(TargetComparer.Default.Equals(Folder("/home/User"), Folder("/home/user")));
        Assert.True(TargetComparer.Default.Equals(Folder("/home/user"), Folder("/home/user/")));
    }

    [MacFact]
    public void MacOS_Default_IsCaseInsensitive()
    {
        Assert.True(TargetComparer.Default.Equals(Folder("/Users/Shared"), Folder("/users/shared/")));
    }

    [UnixFact]
    public void Unix_Root_IsEqualToItself_AndBackslashIsANameCharacter()
    {
        Assert.True(TargetComparer.Default.Equals(Folder("/"), Folder("//")));
        Assert.False(TargetComparer.Default.Equals(Folder("/tmp/a\\b"), Folder("/tmp/a/b")));
    }

    [SymlinkFact]
    public void SymbolicLink_EqualsItsTarget_OnlyWhenResolvingLinks()
    {
        using var temp = new TempDirectory();
        string real = Directory.CreateDirectory(Path.Combine(temp.Path, "real", "sub")).Parent!.FullName;
        string link = Path.Combine(temp.Path, "link");
        Directory.CreateSymbolicLink(link, real);

        Assert.False(TargetComparer.Default.Equals(Folder(link), Folder(real)));
        Assert.True(TargetComparer.ResolvingLinks.Equals(Folder(link), Folder(real)));
        Assert.True(TargetComparer.ResolvingLinks.Equals(Folder(Path.Combine(link, "sub")), Folder(Path.Combine(real, "sub"))));
        Assert.Equal(
            TargetComparer.ResolvingLinks.GetHashCode(Folder(Path.Combine(link, "sub"))),
            TargetComparer.ResolvingLinks.GetHashCode(Folder(Path.Combine(real, "sub"))));
        Assert.False(TargetComparer.ResolvingLinks.Equals(Folder(link), Folder(Path.Combine(real, "sub"))));
    }

    [SymlinkFact]
    public void SymbolicLinkLoop_DoesNotThrow()
    {
        using var temp = new TempDirectory();
        string a = Path.Combine(temp.Path, "a");
        string b = Path.Combine(temp.Path, "b");
        Directory.CreateSymbolicLink(a, b);
        Directory.CreateSymbolicLink(b, a);

        Assert.True(TargetComparer.ResolvingLinks.Equals(Folder(a), Folder(a)));
        Assert.False(TargetComparer.ResolvingLinks.Equals(Folder(Path.Combine(a, "x")), Folder(Path.Combine(temp.Path, "c"))));
    }
}
