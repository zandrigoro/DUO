namespace Duo.Core.Platform;

/// <summary>Kind of a volume, as reported by the OS.</summary>
public enum VolumeKind
{
    Unknown,
    Fixed,
    Removable,
    Network,
    Optical,
    Ram,
    NoRootDirectory,
}

/// <summary>One drive or mounted volume. Sizes are null when the volume is not ready.</summary>
public sealed record VolumeInfo
{
    public required string RootPath { get; init; }

    public string? Label { get; init; }

    public string? FileSystem { get; init; }

    public VolumeKind Kind { get; init; }

    public bool IsReady { get; init; }

    public long? TotalBytes { get; init; }

    public long? FreeBytes { get; init; }
}

/// <summary>List of drives and volumes.</summary>
public interface IVolumeProvider
{
    IReadOnlyList<VolumeInfo> GetVolumes();
}
