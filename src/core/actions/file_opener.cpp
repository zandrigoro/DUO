#include "duo/core/actions/file_opener.h"

#include "../transfers/transfer_files.h"

#include <QFuture>
#include <QPromise>

#include <algorithm>

namespace duo::core {

using platform::OpenResult;
using platform::OpenStatus;

namespace {

constexpr int kThreads = 4;

} // namespace

bool OpenReport::overLimit() const
{
    return files > FileOpener::kMaxAtOnce;
}

FileOpener::FileOpener(std::shared_ptr<platform::DefaultAppLauncher> launcher, QObject *parent)
    : QObject(parent)
    , m_launcher(std::move(launcher))
{
    m_pool.setMaxThreadCount(kThreads);
}

FileOpener::~FileOpener()
{
    m_pool.waitForDone();
}

void FileOpener::open(const ItemsToOpen &items)
{
    if (items.files.isEmpty() && items.folders == 0)
        return;
    OpenReport report;
    report.files = static_cast<int>(items.files.size());
    report.folders = items.folders;
    const auto promise = std::make_shared<QPromise<OpenReport>>();
    promise->future().then(this, [this](const OpenReport &done) { emit finished(done); });
    m_pool.start([promise, report, launcher = m_launcher, files = items.files.first(std::min<qsizetype>(
                                                             items.files.size(), kMaxAtOnce))]() mutable {
        promise->start();
        for (const QString &path : std::as_const(files)) {
            const OpenResult result = transfers_detail::existsAt(QFileInfo(path)) ? launcher->openPath(path)
                                                                                  : OpenResult{OpenStatus::Missing};
            if (result.status == OpenStatus::Opened)
                ++report.opened;
            else
                report.failures.append({path, result});
        }
        promise->addResult(report);
        promise->finish();
    });
}

} // namespace duo::core
