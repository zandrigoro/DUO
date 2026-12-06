#pragma once

#include "duo/core/folders/folder_capabilities.h"
#include "duo/core/folders/folder_read_result.h"
#include "duo/core/model/target.h"

#include <QFuture>

#include <memory>

namespace duo::core {

// The folder contract: every source (local folder, archive, server, cloud, search result,
// collection, ...) looks the same to the pane: a list of objects that can be read and
// refreshed, plus what it allows. New source kinds are added without changing the pane.
//
// read() and refresh() never block the caller: the work runs on a worker thread and the
// future delivers one FolderReadResult. Cancel with QFuture::cancel(): the future then ends
// canceled without a result.
class FolderSource
{
public:
    virtual ~FolderSource() = default;

    virtual const Target &target() const = 0;
    virtual FolderCapabilities capabilities() const = 0;

    virtual QFuture<FolderReadResult> read() = 0;
    virtual QFuture<FolderReadResult> refresh() = 0;
};

// Opens folder sources for the target kinds it knows.
class FolderSourceProvider
{
public:
    virtual ~FolderSourceProvider() = default;

    virtual bool canOpen(const Target &target) const = 0;
    virtual std::unique_ptr<FolderSource> open(const Target &target) const = 0;
};

} // namespace duo::core
