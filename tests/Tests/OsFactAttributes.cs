namespace Duo.Tests;

/// <summary>Runs only on Windows; reported as skipped elsewhere.</summary>
public sealed class WindowsFactAttribute : FactAttribute
{
    public WindowsFactAttribute()
    {
        if (!OperatingSystem.IsWindows())
        {
            Skip = "Windows only.";
        }
    }
}

/// <summary>Runs only on Linux; reported as skipped elsewhere.</summary>
public sealed class LinuxFactAttribute : FactAttribute
{
    public LinuxFactAttribute()
    {
        if (!OperatingSystem.IsLinux())
        {
            Skip = "Linux only.";
        }
    }
}

/// <summary>Runs only on macOS; reported as skipped elsewhere.</summary>
public sealed class MacFactAttribute : FactAttribute
{
    public MacFactAttribute()
    {
        if (!OperatingSystem.IsMacOS())
        {
            Skip = "macOS only.";
        }
    }
}

/// <summary>Runs only on Linux and macOS; reported as skipped on Windows.</summary>
public sealed class UnixFactAttribute : FactAttribute
{
    public UnixFactAttribute()
    {
        if (OperatingSystem.IsWindows())
        {
            Skip = "Linux and macOS only.";
        }
    }
}

/// <summary>Runs only where this process can create a symbolic link (on Windows: Developer Mode or admin).</summary>
public sealed class SymlinkFactAttribute : FactAttribute
{
    private static readonly Lazy<bool> _canCreate = new(Probe);

    public SymlinkFactAttribute()
    {
        if (!_canCreate.Value)
        {
            Skip = "This process cannot create symbolic links (on Windows: enable Developer Mode or run as admin).";
        }
    }

    private static bool Probe()
    {
        using var temp = new TempDirectory();
        string target = Directory.CreateDirectory(Path.Combine(temp.Path, "target")).FullName;
        try
        {
            Directory.CreateSymbolicLink(Path.Combine(temp.Path, "link"), target);
            return true;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }
}
