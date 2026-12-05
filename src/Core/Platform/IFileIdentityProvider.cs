namespace Duo.Core.Platform;

/// <summary>Identifies a file independent of its name: a volume id and a file id on that volume.</summary>
public sealed record FileIdentity(string VolumeId, string FileId);

/// <summary>File identity (survives rename and move inside one volume).</summary>
public interface IFileIdentityProvider
{
    /// <summary>Returns null if the file does not exist.</summary>
    FileIdentity? GetIdentity(string path);
}
