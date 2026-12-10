#pragma once

#include <QString>

#include <atomic>
#include <memory>

namespace duo::tests {

// A cloud of our own (Windows only): a folder whose files are only in "the cloud", made with the
// Cloud Files API of Windows, as OneDrive does it. Nothing goes over the network: this process
// gives Windows the data when somebody reads a file.
class WindowsCloudFolder
{
public:
    // The existing empty folder `path`. nullptr: Windows refuses, and `why` says how.
    static std::unique_ptr<WindowsCloudFolder> create(const QString &path, QString *why);
    virtual ~WindowsCloudFolder() = default;

    // A cloud-only file in it.
    virtual bool addFile(const QString &name, qint64 size) = 0;
    // What such a file has at `offset`.
    static char byteAt(qint64 offset) { return static_cast<char>('a' + offset % 23); }

    std::atomic<int> requests{0};     // how many times Windows asked for data
    std::atomic<int> blockDelayMs{0}; // the time each 1 MB takes
    std::atomic<bool> silent{false};  // no data comes at all (a bad connection)
};

} // namespace duo::tests
