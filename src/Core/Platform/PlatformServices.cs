namespace Duo.Core.Platform;

/// <summary>
/// All OS-specific services, picked once at startup. Code outside the Platform layer uses these instead of calling the OS.
/// Implemented now: drives/volumes list and file attributes. Everything else is an explicit "not implemented yet" stub.
/// </summary>
public sealed class PlatformServices
{
    private PlatformServices(PlatformOs os)
    {
        Os = os;
        Trash = new NotImplementedTrash(os);
        DefaultAppLauncher = new NotImplementedDefaultAppLauncher(os);
        FileIcons = new NotImplementedFileIconProvider(os);
        Volumes = new DotNetVolumeProvider();
        Credentials = new NotImplementedCredentialStore(os);
        FileIdentity = new NotImplementedFileIdentityProvider(os);
        CloudFileState = new NotImplementedCloudFileStateProvider(os);
        FileAttributes = new DotNetFileAttributesProvider();
        Shell = new NotImplementedShellIntegration(os);
    }

    public PlatformOs Os { get; }

    public ITrash Trash { get; }

    public IDefaultAppLauncher DefaultAppLauncher { get; }

    public IFileIconProvider FileIcons { get; }

    public IVolumeProvider Volumes { get; }

    public ICredentialStore Credentials { get; }

    public IFileIdentityProvider FileIdentity { get; }

    public ICloudFileStateProvider CloudFileState { get; }

    public IFileAttributesProvider FileAttributes { get; }

    public IShellIntegration Shell { get; }

    /// <summary>Detects the OS and creates its services.</summary>
    /// <exception cref="PlatformNotSupportedException">The OS is not Windows, macOS or Linux.</exception>
    public static PlatformServices CreateForCurrentOs() => Create(DetectOs());

    public static PlatformServices Create(PlatformOs os) => os switch
    {
        PlatformOs.Windows => ForWindows(),
        PlatformOs.MacOS => ForMacOS(),
        PlatformOs.Linux => ForLinux(),
        _ => throw new ArgumentOutOfRangeException(nameof(os), os, null),
    };

    public static PlatformOs DetectOs()
    {
        if (OperatingSystem.IsWindows())
        {
            return PlatformOs.Windows;
        }

        if (OperatingSystem.IsMacOS())
        {
            return PlatformOs.MacOS;
        }

        if (OperatingSystem.IsLinux())
        {
            return PlatformOs.Linux;
        }

        throw new PlatformNotSupportedException("DUO supports Windows, macOS and Linux.");
    }

    // One factory per OS, so each OS gets its own implementations as they are written.
    private static PlatformServices ForWindows() => new(PlatformOs.Windows);

    private static PlatformServices ForMacOS() => new(PlatformOs.MacOS);

    private static PlatformServices ForLinux() => new(PlatformOs.Linux);
}
