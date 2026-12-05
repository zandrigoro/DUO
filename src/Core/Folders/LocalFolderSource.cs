using System.Security;
using Duo.Core.Model;

namespace Duo.Core.Folders;

/// <summary>Reads a local directory. Async, cancellable; a missing or unreadable directory is an unavailable result.</summary>
public sealed class LocalFolderSource : IFolderSource
{
    private const int CancellationCheckInterval = 256;

    private static readonly EnumerationOptions _enumerationOptions = new()
    {
        RecurseSubdirectories = false,
        IgnoreInaccessible = true,
        AttributesToSkip = 0,
        ReturnSpecialDirectories = false,
    };

    private readonly FolderTarget _target;

    public LocalFolderSource(FolderTarget target)
    {
        ArgumentNullException.ThrowIfNull(target);
        _target = target;
    }

    public Target Target => _target;

    /// <summary>All operations. Real permissions are checked when an operation runs.</summary>
    public FolderCapabilities Capabilities => FolderCapabilities.All;

    public Task<FolderReadResult> ReadAsync(CancellationToken cancellationToken)
    {
        cancellationToken.ThrowIfCancellationRequested();
        return Task.Run(() => Read(cancellationToken), cancellationToken);
    }

    /// <summary>Nothing is cached, so a refresh is a new read.</summary>
    public Task<FolderReadResult> RefreshAsync(CancellationToken cancellationToken) => ReadAsync(cancellationToken);

    private FolderReadResult Read(CancellationToken cancellationToken)
    {
        try
        {
            var directory = new DirectoryInfo(_target.Path);
            if (!directory.Exists)
            {
                return FolderReadResult.Unavailable(UnavailableReason.NotFound);
            }

            var items = new List<FolderItem>();
            foreach (FileSystemInfo entry in directory.EnumerateFileSystemInfos("*", _enumerationOptions))
            {
                if (items.Count % CancellationCheckInterval == 0)
                {
                    cancellationToken.ThrowIfCancellationRequested();
                }

                items.Add(ToItem(entry));
            }

            cancellationToken.ThrowIfCancellationRequested();
            return FolderReadResult.Available(items);
        }
        catch (DirectoryNotFoundException)
        {
            return FolderReadResult.Unavailable(UnavailableReason.NotFound);
        }
        catch (UnauthorizedAccessException)
        {
            return FolderReadResult.Unavailable(UnavailableReason.AccessDenied);
        }
        catch (SecurityException)
        {
            return FolderReadResult.Unavailable(UnavailableReason.AccessDenied);
        }
        catch (IOException)
        {
            // For example a removed disk or a network share that went away.
            return FolderReadResult.Unavailable(UnavailableReason.IoError);
        }
    }

    private static FolderItem ToItem(FileSystemInfo entry)
    {
        bool isFolder = entry is DirectoryInfo;
        return new FolderItem
        {
            Name = entry.Name,
            IsFolder = isFolder,
            Size = entry is FileInfo file ? file.Length : null,
            LastWriteTimeUtc = entry.LastWriteTimeUtc,
        };
    }
}
