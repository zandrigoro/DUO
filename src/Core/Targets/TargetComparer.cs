using System.Text;
using Duo.Core.Model;

namespace Duo.Core.Targets;

/// <summary>
/// The single place in Core that decides whether two targets are the same.
/// Paths are compared as absolute paths, without trailing separators, in Unicode NFC,
/// with case sensitivity from a rule per path (OS default: <see cref="PathCaseRules.CurrentOs"/>).
/// </summary>
/// <remarks>
/// <see cref="Default"/> never touches the disk. <see cref="ResolvingLinks"/> also resolves symbolic links
/// (and junctions) in every path segment, so a link and the folder it points to compare equal; it reads the disk.
/// </remarks>
public sealed class TargetComparer : IEqualityComparer<Target>
{
    private const int MaxLinkDepth = 32;

    private readonly Func<string, bool> _isCaseSensitive;
    private readonly bool _resolveLinks;

    public TargetComparer(Func<string, bool> isCaseSensitive, bool resolveLinks)
    {
        ArgumentNullException.ThrowIfNull(isCaseSensitive);
        _isCaseSensitive = isCaseSensitive;
        _resolveLinks = resolveLinks;
    }

    /// <summary>OS case rules, no disk access.</summary>
    public static TargetComparer Default { get; } = new(PathCaseRules.CurrentOs, resolveLinks: false);

    /// <summary>OS case rules, symbolic links resolved (reads the disk).</summary>
    public static TargetComparer ResolvingLinks { get; } = new(PathCaseRules.CurrentOs, resolveLinks: true);

    public bool Equals(Target? x, Target? y)
    {
        if (ReferenceEquals(x, y))
        {
            return true;
        }

        if (x is null || y is null || x.Kind != y.Kind)
        {
            return false;
        }

        return (x, y) switch
        {
            (FolderTarget a, FolderTarget b) => PathsEqual(a.Path, b.Path),
            (SearchTarget a, SearchTarget b) =>
                PathsEqual(a.RootPath, b.RootPath) && string.Equals(a.Query, b.Query, StringComparison.Ordinal),
            (CollectionTarget a, CollectionTarget b) => a.CollectionId == b.CollectionId,
            (FileTarget a, FileTarget b) => PathsEqual(a.Path, b.Path),
            (ApplicationTarget a, ApplicationTarget b) =>
                PathsEqual(a.Path, b.Path) && string.Equals(a.Arguments ?? "", b.Arguments ?? "", StringComparison.Ordinal),
            (UrlTarget a, UrlTarget b) => string.Equals(NormalizeUrl(a.Url), NormalizeUrl(b.Url), StringComparison.Ordinal),
            _ => false,
        };
    }

    public int GetHashCode(Target obj)
    {
        ArgumentNullException.ThrowIfNull(obj);
        return obj switch
        {
            FolderTarget t => HashCode.Combine(t.Kind, PathHash(t.Path)),
            SearchTarget t => HashCode.Combine(t.Kind, PathHash(t.RootPath), StringComparer.Ordinal.GetHashCode(t.Query)),
            CollectionTarget t => HashCode.Combine(t.Kind, t.CollectionId),
            FileTarget t => HashCode.Combine(t.Kind, PathHash(t.Path)),
            ApplicationTarget t => HashCode.Combine(t.Kind, PathHash(t.Path), StringComparer.Ordinal.GetHashCode(t.Arguments ?? "")),
            UrlTarget t => HashCode.Combine(t.Kind, StringComparer.Ordinal.GetHashCode(NormalizeUrl(t.Url))),
            _ => obj.Kind.GetHashCode(),
        };
    }

    private bool PathsEqual(string a, string b)
    {
        string na = NormalizePath(a);
        string nb = NormalizePath(b);
        StringComparison comparison = _isCaseSensitive(na) || _isCaseSensitive(nb)
            ? StringComparison.Ordinal
            : StringComparison.OrdinalIgnoreCase;
        return string.Equals(na, nb, comparison);
    }

    private int PathHash(string path)
    {
        string n = NormalizePath(path);
        return _isCaseSensitive(n)
            ? StringComparer.Ordinal.GetHashCode(n)
            : StringComparer.OrdinalIgnoreCase.GetHashCode(n);
    }

    private string NormalizePath(string path)
    {
        string result = path.Normalize(NormalizationForm.FormC);
        if (Path.IsPathFullyQualified(result))
        {
            // Resolves "." and ".." and, on Windows, "/" to "\". Pure string work, no disk access.
            result = Path.GetFullPath(result);
            if (_resolveLinks)
            {
                result = ResolveLinks(result, 0).Normalize(NormalizationForm.FormC);
            }
        }

        return Path.TrimEndingDirectorySeparator(result);
    }

    private static string ResolveLinks(string fullPath, int depth)
    {
        string? root = Path.GetPathRoot(fullPath);
        if (string.IsNullOrEmpty(root) || depth > MaxLinkDepth)
        {
            return fullPath;
        }

        string[] segments = fullPath[root.Length..].Split(
            [Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar],
            StringSplitOptions.RemoveEmptyEntries);
        string current = root;
        foreach (string segment in segments)
        {
            string next = Path.Combine(current, segment);
            try
            {
                var info = new FileInfo(next);
                if (info.LinkTarget is not null)
                {
                    FileSystemInfo? final = info.ResolveLinkTarget(returnFinalTarget: true);
                    if (final is not null)
                    {
                        // The link's target may itself sit under another link.
                        next = ResolveLinks(Path.TrimEndingDirectorySeparator(final.FullName), depth + 1);
                    }
                }
            }
            catch (IOException)
            {
                // Link loop or unreadable link: compare the path as it is.
            }
            catch (UnauthorizedAccessException)
            {
            }

            current = next;
        }

        return current;
    }

    private static string NormalizeUrl(string url) =>
        Uri.TryCreate(url, UriKind.Absolute, out Uri? uri)
            ? uri.GetComponents(UriComponents.AbsoluteUri, UriFormat.UriEscaped)
            : url.Normalize(NormalizationForm.FormC);
}
