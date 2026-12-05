namespace Duo.Core.Platform;

/// <summary>State of a file in a synced cloud folder.</summary>
public enum CloudFileState
{
    NotInCloud,
    OnlineOnly,
    AvailableLocally,
    AlwaysKeptLocally,
    Syncing,
    Unknown,
}

/// <summary>Cloud file state (OneDrive, iCloud, Dropbox and similar placeholders).</summary>
public interface ICloudFileStateProvider
{
    CloudFileState GetState(string path);
}
