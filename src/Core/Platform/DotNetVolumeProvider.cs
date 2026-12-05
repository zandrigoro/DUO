namespace Duo.Core.Platform;

/// <summary>Drives and volumes from <see cref="DriveInfo"/>. Works on Windows, macOS and Linux.</summary>
/// <remarks>On Linux and macOS the list includes system mounts (proc, sysfs, ...); filtering them is a later UI decision.</remarks>
internal sealed class DotNetVolumeProvider : IVolumeProvider
{
    public IReadOnlyList<VolumeInfo> GetVolumes()
    {
        var volumes = new List<VolumeInfo>();
        foreach (DriveInfo drive in DriveInfo.GetDrives())
        {
            volumes.Add(ToVolume(drive));
        }

        return volumes;
    }

    private static VolumeInfo ToVolume(DriveInfo drive)
    {
        var volume = new VolumeInfo
        {
            RootPath = drive.RootDirectory.FullName,
            Kind = ToKind(drive.DriveType),
        };

        try
        {
            if (!drive.IsReady)
            {
                return volume;
            }

            return volume with
            {
                IsReady = true,
                Label = drive.VolumeLabel,
                FileSystem = drive.DriveFormat,
                TotalBytes = drive.TotalSize,
                FreeBytes = drive.AvailableFreeSpace,
            };
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            // The volume went away or cannot be queried: list it as not ready.
            return volume;
        }
    }

    private static VolumeKind ToKind(DriveType type) => type switch
    {
        DriveType.Fixed => VolumeKind.Fixed,
        DriveType.Removable => VolumeKind.Removable,
        DriveType.Network => VolumeKind.Network,
        DriveType.CDRom => VolumeKind.Optical,
        DriveType.Ram => VolumeKind.Ram,
        DriveType.NoRootDirectory => VolumeKind.NoRootDirectory,
        _ => VolumeKind.Unknown,
    };
}
