// The search of PaneList (task 035): the name filter and the search in subfolders. See the
// class comment in pane_list.h.

#include "duo/core/list/pane_list.h"

#include "duo/core/targets/target_comparer.h"

#include <QDir>
#include <QFileInfo>
#include <QPromise>
#include <QThreadPool>

#include <numeric>
#include <utility>

namespace duo::core {

namespace {

// `path` relative to `root` with "/" between the parts; empty when it is not inside it.
QString relativeTo(const QString &root, const QString &path)
{
    const QString cleanRoot = QDir::cleanPath(root);
    const QString cleanPath = QDir::cleanPath(path);
    if (!TargetComparer::standard().isAtOrInside(cleanRoot, cleanPath)
        || TargetComparer::standard().pathsEqual(cleanPath, cleanRoot))
        return {};
    return QDir(cleanRoot).relativeFilePath(cleanPath);
}

} // namespace

const PaneList::TabSearch &PaneList::search() const
{
    static const TabSearch none;
    if (!m_tabId)
        return none;
    const auto found = m_searches.constFind(*m_tabId);
    return found == m_searches.cend() ? none : *found;
}

PaneList::TabSearch *PaneList::activeSearch()
{
    if (!m_tabId)
        return nullptr;
    return &m_searches[*m_tabId];
}

void PaneList::setSearchRowShown(bool shown)
{
    TabSearch *tabSearch = activeSearch();
    if (!tabSearch || (tabSearch->rowShown == shown && (shown || tabSearch->text.isEmpty())))
        return;
    tabSearch->rowShown = shown;
    if (!shown)
        tabSearch->text.clear();
    applySearch(true);
}

void PaneList::setSearchText(const QString &text)
{
    TabSearch *tabSearch = activeSearch();
    if (!tabSearch || tabSearch->text == text)
        return;
    tabSearch->text = text;
    if (!text.isEmpty())
        tabSearch->rowShown = true;
    applySearch(false);
}

void PaneList::setSearchInSubfolders(bool on)
{
    TabSearch *tabSearch = activeSearch();
    if (!tabSearch || tabSearch->inSubfolders == on)
        return;
    tabSearch->inSubfolders = on;
    applySearch(true);
}

void PaneList::applySearch(bool restartNow)
{
    const TabSearch &tabSearch = search();
    const bool filterChanges = m_model.nameFilter().text() != tabSearch.text;
    m_model.setNameFilter(NameMatcher(tabSearch.text));
    const bool wanted = tabSearch.inSubfolders && !tabSearch.text.isEmpty() && !folderPath().isEmpty();
    if (!wanted) {
        const bool left = showsResults();
        if (left)
            leaveResults();
        emit searchChanged();
        if (filterChanges && !left)
            emit statusChanged(); // the counts ("Showing 3 of 120")
        return;
    }
    if (!showsResults()) {
        // The folder is not read nor watched while the results are shown.
        cancelRead();
        m_watcher.reset();
        m_hintTimer.stop();
        m_dirty = false;
        m_firstHint.invalidate();
        m_volumeRetryTimer.stop();
        m_waitingForVolume = false;
        m_reason.reset();
        m_status = Status::Ready;
        m_searchState = SearchState::Running;
        ++m_resultsGeneration;
        m_foundWaiting.clear();
        m_model.clear();
        emit viewChanged(); // the Folder column
        emit canStopChanged();
    }
    if (restartNow) {
        startSearch();
    } else {
        // Typing: the old search stops at once, the new one starts after a pause.
        m_search.stop();
        if (m_searchState != SearchState::Running) {
            m_searchState = SearchState::Running;
            emit canStopChanged();
        }
        m_searchPause.start();
    }
    emit searchChanged();
    emit statusChanged();
}

void PaneList::startSearch()
{
    m_searchPause.stop();
    ++m_resultsGeneration;
    m_foundWaiting.clear();
    m_mergeWatcher.setFuture({});
    m_mergeFuture = {};
    m_model.clear();
    const bool wasRunning = m_searchState == SearchState::Running;
    m_searchState = SearchState::Running;
    m_search.start(folderPath(), NameMatcher(search().text), m_settings.showHidden());
    if (!wasRunning)
        emit canStopChanged();
    emit searchChanged();
    emit statusChanged();
}

void PaneList::leaveResults()
{
    m_search.stop();
    m_searchPause.stop();
    ++m_resultsGeneration;
    m_foundWaiting.clear();
    m_mergeWatcher.setFuture({});
    m_mergeFuture = {};
    m_searchState = SearchState::None;
    emit canStopChanged();
    emit viewChanged(); // the Folder column goes
    if (m_target) {
        const Target target = *m_target;
        startRead(target, false);
    }
}

void PaneList::onSearchFound()
{
    m_foundWaiting.append(m_search.takeFound());
    mergeFound();
}

void PaneList::mergeFound()
{
    if (!showsResults() || m_mergeFuture.isRunning() || m_foundWaiting.isEmpty())
        return;
    QList<FolderItem> all = m_model.items();
    const auto oldCount = static_cast<std::size_t>(all.size());
    all.append(std::exchange(m_foundWaiting, {}));
    auto promise = std::make_shared<QPromise<PreparedRead>>();
    m_mergeFuture = promise->future();
    promise->start();
    QThreadPool::globalInstance()->start([promise, all = std::move(all), oldCount, locale = m_collationLocale]() mutable {
        PreparedRead prepared;
        const auto count = static_cast<std::size_t>(all.size());
        prepared.diff.previous.assign(count, -1);
        std::iota(prepared.diff.previous.begin(), prepared.diff.previous.begin() + static_cast<std::ptrdiff_t>(oldCount), 0);
        prepared.diff.changed.assign(count, 0);
        prepared.diff.anyChange = count > oldCount;
        prepared.listing = prepareListing(std::move(all), locale);
        promise->addResult(std::move(prepared));
        promise->finish();
    });
    m_mergeWatcher.setProperty("generation", m_resultsGeneration);
    m_mergeWatcher.setFuture(m_mergeFuture);
}

void PaneList::recheckResults(QList<ReportedRename> renames)
{
    if (!showsResults())
        return;
    m_recheckRenames.append(std::move(renames));
    m_recheckWanted = true;
    if (m_mergeFuture.isRunning())
        return; // after the running merge
    m_recheckWanted = false;
    renames = std::exchange(m_recheckRenames, {});
    QList<FolderItem> before = m_model.items();
    auto promise = std::make_shared<QPromise<PreparedRead>>();
    m_mergeFuture = promise->future();
    promise->start();
    QThreadPool::globalInstance()->start([promise, before = std::move(before), renames = std::move(renames),
                                          root = folderPath(), locale = m_collationLocale]() {
        const QString base = QDir(root).filePath(QStringLiteral("x")).chopped(1);
        QList<FolderItem> after;
        after.reserve(before.size());
        for (FolderItem item : before) {
            for (const auto &[from, to] : renames) {
                if (item.relativePath() == from) {
                    const qsizetype slash = to.lastIndexOf(QLatin1Char('/'));
                    item.name = slash < 0 ? to : to.mid(slash + 1);
                } else if (item.folder == from || item.folder.startsWith(from + QLatin1Char('/'))) {
                    item.folder = to + item.folder.mid(from.size());
                }
            }
            const QFileInfo info(base + item.relativePath());
            if (info.exists() || info.isSymLink())
                after.append(std::move(item));
        }
        PreparedRead prepared;
        prepared.diff = diffListings(before, after, renames);
        prepared.listing = prepareListing(std::move(after), locale);
        promise->addResult(std::move(prepared));
        promise->finish();
    });
    m_mergeWatcher.setProperty("generation", m_resultsGeneration);
    m_mergeWatcher.setFuture(m_mergeFuture);
}

void PaneList::onMerged()
{
    QFuture<PreparedRead> future = m_mergeWatcher.future();
    const bool current = m_mergeWatcher.property("generation").toULongLong() == m_resultsGeneration;
    m_mergeWatcher.setFuture({});
    m_mergeFuture = {};
    if (current && showsResults() && future.resultCount() > 0) {
        PreparedRead prepared = future.takeResult();
        if (prepared.diff.anyChange) {
            m_progress = prepared.listing.items.size();
            m_model.applyRefresh(std::move(prepared.listing), prepared.diff);
            emit statusChanged();
        }
    }
    if (m_recheckWanted)
        recheckResults();
    else
        mergeFound();
}

void PaneList::onSearchFinished()
{
    m_foundWaiting.append(m_search.takeFound());
    mergeFound();
    m_searchState = SearchState::Done;
    emit canStopChanged();
    emit searchChanged();
    emit statusChanged();
}

void PaneList::stopSearch()
{
    m_search.stop();
    m_searchPause.stop();
    m_foundWaiting.append(m_search.takeFound());
    mergeFound();
    m_searchState = SearchState::Stopped;
    emit canStopChanged();
    emit searchChanged();
    emit statusChanged();
}

void PaneList::resultsMayHaveChanged()
{
    recheckResults();
}

void PaneList::resultRenamed(const QString &from, const QString &to)
{
    if (!showsResults())
        return;
    const QString relativeFrom = relativeTo(folderPath(), from);
    const QString relativeTo_ = relativeTo(folderPath(), to);
    if (relativeFrom.isEmpty() || relativeTo_.isEmpty())
        return;
    recheckResults({{relativeFrom, relativeTo_}});
}

} // namespace duo::core
