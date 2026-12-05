namespace Duo.Core.Targets;

/// <summary>
/// Decides whether names under a path are case-sensitive.
/// The default follows the OS: Windows and macOS are case-insensitive by default, Linux and other Unix systems are case-sensitive.
/// A rule that asks the disk itself (case-sensitive APFS, per-folder case sensitivity on NTFS) can be plugged in later.
/// </summary>
public static class PathCaseRules
{
    public static Func<string, bool> CurrentOs { get; } =
        OperatingSystem.IsWindows() || OperatingSystem.IsMacOS() ? AlwaysInsensitive : AlwaysSensitive;

    public static bool AlwaysSensitive(string path) => true;

    public static bool AlwaysInsensitive(string path) => false;
}
