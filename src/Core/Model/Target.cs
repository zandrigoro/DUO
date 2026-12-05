using System.Text.Json.Serialization;

namespace Duo.Core.Model;

/// <summary>Kind of a target. Matches the JSON "kind" discriminator.</summary>
public enum TargetKind
{
    Folder,
    Search,
    Collection,
    File,
    Application,
    Url,
}

/// <summary>
/// What a tab shows (or launches). Stored as typed data: the kind is the CLR type,
/// the parameters are typed properties. Never encode a target as a string with separators.
/// </summary>
/// <remarks>
/// Targets have reference equality on purpose. To decide whether two targets are the same place,
/// use <see cref="Duo.Core.Targets.TargetComparer"/>, the only place where target equality is decided.
/// </remarks>
[JsonPolymorphic(TypeDiscriminatorPropertyName = "kind")]
[JsonDerivedType(typeof(FolderTarget), "folder")]
[JsonDerivedType(typeof(SearchTarget), "search")]
[JsonDerivedType(typeof(CollectionTarget), "collection")]
[JsonDerivedType(typeof(FileTarget), "file")]
[JsonDerivedType(typeof(ApplicationTarget), "application")]
[JsonDerivedType(typeof(UrlTarget), "url")]
public abstract class Target
{
    [JsonIgnore]
    public abstract TargetKind Kind { get; }

    /// <summary>
    /// True for file, application and URL targets: a click launches them and the pane does not change.
    /// False for folder, search and collection targets, which open in a pane.
    /// </summary>
    [JsonIgnore]
    public bool IsExternal => Kind is TargetKind.File or TargetKind.Application or TargetKind.Url;
}

/// <summary>A folder. For now a local path; other locations (server, cloud, archive) get their own typed parameters later.</summary>
public sealed class FolderTarget : Target
{
    public required string Path { get; init; }

    [JsonIgnore]
    public override TargetKind Kind => TargetKind.Folder;
}

/// <summary>A search: where to search and what to look for.</summary>
public sealed class SearchTarget : Target
{
    public required string RootPath { get; init; }

    public required string Query { get; init; }

    [JsonIgnore]
    public override TargetKind Kind => TargetKind.Search;
}

/// <summary>A collection: a named list of references to objects in different places.</summary>
public sealed class CollectionTarget : Target
{
    public required Guid CollectionId { get; init; }

    [JsonIgnore]
    public override TargetKind Kind => TargetKind.Collection;
}

/// <summary>External: a file opened with its default application.</summary>
public sealed class FileTarget : Target
{
    public required string Path { get; init; }

    [JsonIgnore]
    public override TargetKind Kind => TargetKind.File;
}

/// <summary>External: an application started with optional arguments.</summary>
public sealed class ApplicationTarget : Target
{
    public required string Path { get; init; }

    public string? Arguments { get; init; }

    [JsonIgnore]
    public override TargetKind Kind => TargetKind.Application;
}

/// <summary>External: a URL opened in the default browser.</summary>
public sealed class UrlTarget : Target
{
    public required string Url { get; init; }

    [JsonIgnore]
    public override TargetKind Kind => TargetKind.Url;
}
