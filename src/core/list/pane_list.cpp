#include "duo/core/list/pane_list.h"

#include "duo/core/list/file_list_columns.h"

#include "duo/core/platform/directory_lister.h"
#include "duo/core/platform/path_case.h"
#include "duo/core/platform/volume_root.h"
#include "duo/core/targets/target_comparer.h"

#include <QDir>
#include <QFileInfo>
#include <QThreadPool>

#include <algorithm>
#include <memory>
#include <vector>
#include <utility>

namespace duo::core {

PaneList::PaneList(WindowLayoutState &state, PaneSide side, ListSettings &settings,
                   const FolderSourceRegistry &registry, QObject *parent)
    : QObject(parent)
    , m_state(state)
    , m_side(side)
    , m_settings(settings)
    , m_registry(registry)
    , m_watcherFactory(platform::createFolderWatcher)
{
    m_model.setShowHidden(m_settings.showHidden());

    m_longReadTimer.setSingleShot(true);
    m_longReadTimer.setInterval(kLongReadMs);
    connect(&m_longReadTimer, &QTimer::timeout, this, [this] { setLongRead(isReading()); });
    m_hintTimer.setSingleShot(true);
    m_hintTimer.setInterval(kCoalesceMs);
    connect(&m_hintTimer, &QTimer::timeout, this, [this] {
        if (m_dirty && !isReading() && !m_waitingForVolume)
            startRefresh();
    });
    m_volumeRetryTimer.setSingleShot(true);
    m_volumeRetryTimer.setInterval(kVolumeRetryMs);
    connect(&m_volumeRetryTimer, &QTimer::timeout, this, [this] {
        if (m_waitingForVolume && !isReading())
            startRefresh();
    });
    m_noticeTimer.setSingleShot(true);
    m_noticeTimer.setInterval(kNoticeMs);
    connect(&m_noticeTimer, &QTimer::timeout, this, &PaneList::dismissVanishedNotice);

    connect(&m_readWatcher, &QFutureWatcher<FolderReadResult>::progressValueChanged, this,
            &PaneList::onReadProgress);
    connect(&m_preparedWatcher, &QFutureWatcher<PreparedRead>::finished, this,
            &PaneList::onPrepared);
    connect(&m_state, &WindowLayoutState::changed, this, &PaneList::syncWithTab);
    connect(&m_state, &WindowLayoutState::tabViewChanged, this, [this](PaneSide changedSide) {
        if (changedSide == m_side)
            applyTabView();
    });
    connect(&m_settings, &ListSettings::showHiddenChanged, this, [this](bool show) {
        m_model.setShowHidden(show);
        if (showsResults() && m_searchState != SearchState::Stopped)
            startSearch(); // hidden items follow the setting
        emit statusChanged(); // the counts changed
    });
    m_searchPause.setSingleShot(true);
    m_searchPause.setInterval(kSearchPauseMs);
    connect(&m_searchPause, &QTimer::timeout, this, [this] {
        if (showsResults())
            startSearch();
    });
    m_deviceId = [](const QString &path) { return platform::folderDeviceId(path); };
    replaceSearch();
    connect(&m_mergeWatcher, &QFutureWatcher<PreparedRead>::finished, this, &PaneList::onMerged);

    syncWithTab();
}

PaneList::~PaneList()
{
    cancelRead();
    m_search->stop();
    for (const TabSearch &tabSearch : std::as_const(m_searches)) {
        if (tabSearch.parked && tabSearch.parked->search)
            tabSearch.parked->search->stop();
    }
}

QString PaneList::folderPath() const
{
    const FolderTarget *folder = m_target ? m_target->as<FolderTarget>() : nullptr;
    return folder ? folder->path : QString();
}

ViewState PaneList::currentView() const
{
    const Tab *tab = m_state.activeTab(m_side);
    return tab ? tab->view() : ViewState{};
}

void PaneList::syncWithTab()
{
    const Tab *tab = m_state.activeTab(m_side);
    const std::optional<QUuid> tabId = tab ? std::optional<QUuid>(tab->id()) : std::nullopt;
    const bool sameTarget = m_target && tab && TargetComparer::standard().equals(*m_target, tab->target());
    if (tabId == m_tabId && (sameTarget || (!tab && !m_target)))
        return; // the same tab shows the same target: nothing to do

    const bool otherTab = tabId != m_tabId;
    // Going to another folder in the same tab clears its search text (the tick and the filters
    // stay). The results of the place being left are dropped; those of a tab being left stay
    // with that tab (keepLeavingTab).
    if (tab && !otherTab) {
        if (TabSearch *tabSearch = activeSearch())
            tabSearch->text.clear();
    }
    if (showsResults() && (!otherTab || !tab)) {
        m_search->stop();
        m_searchPause.stop();
        ++m_resultsGeneration;
        m_foundWaiting.clear();
        m_mergeWatcher.setFuture({});
        m_mergeFuture = {};
        m_searchState = SearchState::None;
        emit canStopChanged();
    }
    // Coming out of a folder in the same tab: focus the folder it came out of (the first one
    // below the new folder on the way back to the old one). Another tab: its own place.
    QString focus;
    m_scrollToRestore.reset();
    if (tab && !otherTab) {
        const FolderTarget *next = tab->target().as<FolderTarget>();
        const QString previous = folderPath();
        if (next && !previous.isEmpty())
            focus = TargetComparer::standard().firstSegmentBelow(next->path, previous);
    } else if (tab) {
        keepLeavingTab();
        focus = tab->view().focusedName;
        m_scrollOffset = tab->view().scrollOffset; // until the view reports another one
        if (!focus.isEmpty() || m_scrollOffset > 0)
            m_scrollToRestore = m_scrollOffset;
    }

    setNotice(std::nullopt); // a navigation closes the vanished-folder message
    m_tabId = tabId;
    if (otherTab)
        m_model.clear(); // the other tab's sort is not applied to the rows being left
    applyTabView();
    if (otherTab)
        dropClosedTabs();
    if (tab) {
        if (otherTab && restoreParkedResults(*tab))
            return;
        if (otherTab && showKeptListing(*tab)) {
            applySearch(true);
            return;
        }
        // A tab shown after another one (also the first tab at start: a restored workspace)
        // whose folder is gone is handled as a re-read that finds it gone (task 017).
        startRead(tab->target(), otherTab || m_followVanishedNextMove);
        m_focusAfterRead = focus;
        applySearch(true);
    } else {
        cancelRead();
        m_watcher.reset();
        m_target.reset();
        m_model.clear();
        m_status = Status::NoFolder;
        m_model.setNameFilter({});
        m_model.setColumnFilters({});
        emit statusChanged();
        emit searchChanged();
    }
}

void PaneList::keepLeavingTab()
{
    if (!m_tabId)
        return;
    if (showsResults()) {
        parkResults(); // the results stay with the tab (task 036)
        return;
    }
    const int row = m_model.focusedRow();
    const QString focused = row >= 0 ? m_model.itemAt(row).name : QString();
    m_state.rememberTabPlace(*m_tabId, focused, m_scrollOffset);

    if (m_status != Status::Ready || !m_target)
        return; // only a complete listing is kept
    std::erase_if(m_kept, [&](const KeptListing &kept) { return kept.tabId == *m_tabId; });
    m_kept.insert(m_kept.begin(), KeptListing{*m_tabId, *m_target, m_model.listing(), m_volumeRoot});
    while (m_kept.size() > static_cast<std::size_t>(kKeptListings))
        m_kept.pop_back();
}

bool PaneList::showKeptListing(const Tab &tab)
{
    const auto found = std::find_if(m_kept.begin(), m_kept.end(), [&](const KeptListing &kept) {
        return kept.tabId == tab.id();
    });
    if (found == m_kept.end())
        return false;
    if (!TargetComparer::standard().equals(found->target, tab.target())) {
        m_kept.erase(found);
        return false;
    }
    KeptListing kept = std::move(*found);
    m_kept.erase(found);

    // As startRead(), but the rows are there at once. The place is announced when the read
    // below confirms the folder is still there.
    cancelRead();
    m_target = kept.target;
    m_placeToAnnounce = true;
    m_focusAfterRead.clear();
    m_reason.reset();
    m_waitingForVolume = false;
    m_volumeRetryTimer.stop();
    m_hintTimer.stop();
    m_dirty = false;
    m_firstHint.invalidate();
    m_renames.clear();
    m_watcher.reset();
    watchFolder();

    m_status = Status::Ready;
    m_volumeRoot = kept.volumeRoot;
    m_progress = kept.listing.items.size();
    m_model.setListing(std::move(kept.listing), tab.view().focusedName,
                       platform::defaultPathCaseSensitivity(folderPath()));
    emit statusChanged();
    // The tab was not watched while it was not active: read it again, merged by difference.
    startRefresh();
    return true;
}

void PaneList::applyTabView()
{
    m_model.setSort(currentView().sort);
    emit viewChanged();
}

void PaneList::startRead(const Target &target, bool followVanished)
{
    cancelRead();
    m_followVanished = followVanished;
    m_target = target;
    m_placeToAnnounce = true;
    m_focusAfterRead.clear();
    m_model.clear();
    m_progress = 0;
    m_reason.reset();
    m_volumeRoot.clear();
    m_waitingForVolume = false;
    m_volumeRetryTimer.stop();
    m_hintTimer.stop();
    m_dirty = false;
    m_firstHint.invalidate();
    m_renames.clear();

    // The watch follows the shown folder; it starts before the read, so a change made while
    // the folder is read is not lost (it causes one more read).
    m_watcher.reset();
    watchFolder();

    m_source = m_registry.open(target);
    if (!m_source) {
        m_watcher.reset();
        m_status = Status::NoFolder;
        emit statusChanged();
        return;
    }
    m_status = Status::Reading;
    beginRead(ReadKind::First);
    emit statusChanged();
}

void PaneList::startRefresh()
{
    if (isReading() || !m_target)
        return;
    m_source = m_registry.open(*m_target);
    if (!m_source)
        return;
    m_hintTimer.stop();
    m_dirty = false;
    m_firstHint.invalidate();
    m_followVanished = false;
    beginRead(ReadKind::Refresh);
}

void PaneList::beginRead(ReadKind kind)
{
    m_running = kind;
    ++m_readsStarted;
    m_longReadTimer.start();

    // A re-read is compared with the rows shown now; reported renames help to match them.
    QList<FolderItem> before;
    QList<ReportedRename> renames;
    if (kind == ReadKind::Refresh) {
        before = m_model.items();
        renames = std::exchange(m_renames, {});
    } else {
        m_renames.clear();
    }

    m_readFuture = m_source->read();
    m_preparedFuture = m_readFuture.then(
        QThreadPool::globalInstance(),
        [locale = m_collationLocale, kind, followVanished = m_followVanished,
         before = std::move(before),
         renames = std::move(renames), path = folderPath(), volumeRoot = m_volumeRoot,
         checks = m_volumeChecks](FolderReadResult result) {
            PreparedRead prepared;
            if (result.isAvailable()) {
                if (kind == ReadKind::Refresh)
                    prepared.diff = diffListings(before, result.itemList(), renames);
                prepared.listing = prepareListing(result.itemList(), locale);
                if (!path.isEmpty())
                    prepared.volumeRoot = platform::volumeRootOf(path);
                return prepared;
            }
            prepared.unavailable = result.reason();
            if ((kind == ReadKind::Refresh || followVanished) && !path.isEmpty()
                && (result.reason() == UnavailableReason::NotFound
                    || result.reason() == UnavailableReason::DeviceNotReady)) {
                prepared.vanished = planForVanishedFolder(path, volumeRoot, checks);
            }
            return prepared;
        });
    m_readWatcher.setFuture(m_readFuture);
    m_preparedWatcher.setFuture(m_preparedFuture);
}

void PaneList::cancelRead()
{
    m_readFuture.cancel();
    m_preparedFuture.cancel();
    m_readWatcher.setFuture({});
    m_preparedWatcher.setFuture({});
    m_readFuture = {};
    m_preparedFuture = {};
    m_source.reset();
    m_running.reset();
    m_longReadTimer.stop();
    setLongRead(false);
}

void PaneList::setLongRead(bool longRead)
{
    if (m_longRead == longRead)
        return;
    m_longRead = longRead;
    emit canStopChanged();
}

void PaneList::onReadProgress(int value)
{
    if (m_status != Status::Reading || value <= m_progress)
        return;
    m_progress = value;
    emit statusChanged();
}

void PaneList::onPrepared()
{
    QFuture<PreparedRead> future = m_preparedWatcher.future();
    // A replaced read never gets here: setFuture() drops the old future's pending signals.
    if (!m_running || future.isCanceled() || future.resultCount() == 0)
        return;
    const ReadKind kind = *m_running;
    // Taken, not copied: the rows must not stay shared with the future (a shared list would be
    // copied on the first write).
    PreparedRead prepared = future.takeResult();
    future = {};
    cancelRead(); // only clears: the read is done

    if (kind == ReadKind::Refresh) {
        applyRefreshResult(std::move(prepared));
    } else if (applyVanished(prepared)) {
        // the parent folder is being read, or the pane waits for the volume
    } else if (prepared.unavailable) {
        m_status = Status::Unavailable;
        m_reason = prepared.unavailable;
        m_model.clear();
        emit statusChanged();
    } else {
        m_status = Status::Ready;
        m_volumeRoot = prepared.volumeRoot;
        m_progress = prepared.listing.items.size();
        m_model.setListing(std::move(prepared.listing), m_focusAfterRead,
                           platform::defaultPathCaseSensitivity(folderPath()));
        watchFolder(); // when the folder could not be watched before the read
        emit statusChanged();
        announcePlace();
    }
    scheduleRefresh(); // hints that came during the read
}

void PaneList::applyRefreshResult(PreparedRead prepared)
{
    if (!prepared.unavailable) {
        const bool statusChanges = m_status != Status::Ready;
        m_status = Status::Ready;
        m_reason.reset();
        m_waitingForVolume = false;
        m_volumeRetryTimer.stop();
        m_volumeRoot = prepared.volumeRoot;
        m_progress = prepared.listing.items.size();
        const bool rowsChange = prepared.diff.anyChange;
        if (rowsChange) {
            m_model.applyRefresh(std::move(prepared.listing), prepared.diff);
        } else {
            // Nothing changed: the new read is not used. Freeing 100,000 items takes some
            // 10-30 ms, so it is done on a worker thread, not here.
            auto unused = std::make_shared<PreparedListing>(std::move(prepared.listing));
            QThreadPool::globalInstance()->start([unused = std::move(unused)]() mutable {
                unused.reset();
            });
        }
        watchFolder();
        if (statusChanges || rowsChange)
            emit statusChanged(); // counts, or the list is back
        announcePlace(); // a kept listing confirmed, or the drive is back
        return;
    }

    if (applyVanished(prepared))
        return;

    // Another reason (access denied, an I/O error): shown like after a first read.
    m_waitingForVolume = false;
    if (m_status == Status::Unavailable && m_reason == prepared.unavailable)
        return;
    m_status = Status::Unavailable;
    m_reason = prepared.unavailable;
    m_model.clear();
    emit statusChanged();
}

bool PaneList::applyVanished(const PreparedRead &prepared)
{
    if (!prepared.unavailable || !prepared.vanished)
        return false;
    if (prepared.vanished->volumeUnavailable) {
        // The drive is gone, not the folder: stay, keep the rows, look again later. The
        // watch is dropped (it holds the folder open).
        m_watcher.reset();
        m_volumeRetryTimer.start();
        if (m_waitingForVolume)
            return true; // still gone: nothing new to show
        m_waitingForVolume = true;
        m_status = Status::Unavailable;
        m_reason = UnavailableReason::DeviceNotReady;
        emit statusChanged();
        return true;
    }
    if (prepared.vanished->openPath.isEmpty())
        return false;
    // The folder is gone: its nearest existing parent, in the same tab, as a normal move
    // (syncWithTab focuses the child on the way to the vanished folder).
    const QString vanished = folderPath();
    const QString opened = prepared.vanished->openPath;
    m_state.navigateActiveTab(m_side, FolderTarget{opened});
    QString name = QFileInfo(QDir::cleanPath(vanished)).fileName();
    if (name.isEmpty())
        name = QDir::toNativeSeparators(vanished);
    setNotice(VanishedNotice{name, opened});
    return true;
}

void PaneList::rememberShownPlace()
{
    if (!m_tabId || m_status != Status::Ready || showsResults())
        return; // while reading there is no focused row yet: the kept place stays
    const int row = m_model.focusedRow();
    const QString focused = row >= 0 ? m_model.itemAt(row).name : QString();
    m_state.rememberTabPlace(*m_tabId, focused, m_scrollOffset);
}

void PaneList::refresh()
{
    if (showsResults()) {
        startSearch(); // searches again
        return;
    }
    if (!m_target || isReading())
        return;
    if (m_status == Status::Ready || m_waitingForVolume) {
        startRefresh();
        return;
    }
    if (m_status == Status::Unavailable || m_status == Status::Stopped) {
        const Target target = *m_target;
        startRead(target, false);
    }
}

void PaneList::refreshAfterChange()
{
    if (showsResults()) {
        recheckResults();
        return;
    }
    if (isReading()) {
        onHint(); // what this read finds may be older: one more follows
        return;
    }
    refresh();
}

void PaneList::itemRenamed(const QString &oldName, const QString &newName)
{
    if (showsResults()) {
        recheckResults({{oldName, newName}});
        return;
    }
    m_renames.append({oldName, newName});
    refreshAfterChange();
}

void PaneList::folderRenamed(const QString &from, const QString &to)
{
    for (KeptListing &kept : m_kept) {
        const FolderTarget *folder = kept.target.as<FolderTarget>();
        const QString path = folder ? TargetComparer::standard().renamedPath(folder->path, from, to)
                                    : QString();
        if (!path.isEmpty())
            kept.target = FolderTarget{path};
    }
    const QString path = TargetComparer::standard().renamedPath(folderPath(), from, to);
    if (path.isEmpty())
        return;
    const bool firstRead = m_status == Status::Reading;
    const bool followVanished = m_followVanished;
    const QString focus = m_focusAfterRead;
    cancelRead(); // of the old path
    m_target = FolderTarget{path};
    m_watcher.reset();
    if (firstRead) {
        startRead(Target(*m_target), followVanished);
        m_focusAfterRead = focus;
        return;
    }
    watchFolder();
    refresh();
}

bool PaneList::isHeld() const
{
    const QString path = folderPath();
    return !path.isEmpty() && m_heldFolders.holds(path);
}

void PaneList::setHeldFolders(const PathSet &paths)
{
    if (m_heldFolders == paths)
        return;
    const bool before = isHeld();
    m_heldFolders = paths;
    const bool now = isHeld();
    if (now) {
        m_watcher.reset();
    } else if (before && m_status != Status::NoFolder) {
        watchFolder();
        onHint(); // what happened meanwhile
    }
}

void PaneList::stop()
{
    if (m_searchState == SearchState::Running) {
        stopSearch();
        return;
    }
    if (!m_running)
        return;
    const ReadKind kind = *m_running;
    cancelRead();
    m_dirty = false;
    m_firstHint.invalidate();
    if (kind == ReadKind::First) {
        m_status = Status::Stopped;
        m_model.clear();
        emit statusChanged();
    }
}

void PaneList::setWatcherFactory(platform::FolderWatcherFactory factory)
{
    m_watcherFactory = std::move(factory);
    m_watcher.reset();
    if (m_status != Status::NoFolder)
        watchFolder();
}

void PaneList::watchFolder()
{
    const QString path = folderPath();
    if (path.isEmpty() || !m_watcherFactory || isHeld() || showsResults())
        return;
    if (m_watcher && m_watcher->isWatching() && !m_watcherFailed)
        return;
    m_watcher.reset();
    m_watcherFailed = false;
    m_watcher = m_watcherFactory(path);
    if (!m_watcher)
        return;
    connect(m_watcher.get(), &platform::FolderWatcher::changed, this, &PaneList::onHint);
    connect(m_watcher.get(), &platform::FolderWatcher::renamed, this,
            [this](const QString &oldName, const QString &newName) {
                m_renames.append({oldName, newName});
            });
    connect(m_watcher.get(), &platform::FolderWatcher::failed, this, [this] {
        m_watcherFailed = true; // watched anew after the next read
        onHint();
    });
}

void PaneList::onHint()
{
    if (showsResults())
        return; // other changes on the disk do not update the results
    if (!m_dirty)
        m_firstHint.start();
    m_dirty = true;
    scheduleRefresh();
}

void PaneList::scheduleRefresh()
{
    if (!m_dirty || isReading() || m_waitingForVolume)
        return;
    if (m_status != Status::Ready && m_status != Status::Unavailable)
        return;
    // Waits for a quiet moment (restarted by every hint), but not for ever.
    if (m_hintTimer.isActive() && m_firstHint.isValid()
        && m_firstHint.elapsed() >= kMaxHintDelayMs)
        return;
    m_hintTimer.start();
}

void PaneList::setNotice(std::optional<VanishedNotice> notice)
{
    if (!notice && !m_notice)
        return;
    m_notice = std::move(notice);
    if (m_notice)
        m_noticeTimer.start();
    else
        m_noticeTimer.stop();
    emit vanishedNoticeChanged();
}

void PaneList::announcePlace()
{
    if (!m_placeToAnnounce || !m_target)
        return;
    m_placeToAnnounce = false;
    const Target target = *m_target; // a slot may move this pane
    emit placeShown(target);
}

void PaneList::dismissVanishedNotice()
{
    setNotice(std::nullopt);
}

void PaneList::focusItemNamed(const QString &name)
{
    if (m_status == Status::Reading)
        m_focusAfterRead = name;
    else if (m_status == Status::Ready)
        m_model.focusItemNamed(name, platform::defaultPathCaseSensitivity(folderPath()));
}

void PaneList::sortBy(FileListColumn column)
{
    ViewState view = currentView();
    const QString id = fileListColumnId(column);
    if (view.sort.column == id) {
        view.sort.direction = view.sort.direction == SortDirection::Ascending
                                  ? SortDirection::Descending
                                  : SortDirection::Ascending;
    } else {
        view.sort = SortState{id, SortDirection::Ascending};
    }
    m_state.setActiveTabView(m_side, view);
}

QList<ColumnState> PaneList::columns() const
{
    QList<ColumnState> all = completeFileListColumns(currentView().columns);
    // Folder: shown with search results only (task 035).
    all[fileListColumnPosition(all, FileListColumn::Folder)].visible = showsResults();
    return all;
}

bool PaneList::isColumnVisible(FileListColumn column) const
{
    const QList<ColumnState> all = columns();
    return all[fileListColumnPosition(all, column)].visible;
}

void PaneList::changeColumns(const std::function<void(QList<ColumnState> &)> &change)
{
    if (!m_state.activeTab(m_side))
        return;
    ViewState view = currentView();
    const QList<ColumnState> before = completeFileListColumns(view.columns);
    QList<ColumnState> after = before;
    change(after);
    after = completeFileListColumns(after);
    if (after == before)
        return; // nothing really changes: no notification
    view.columns = after;
    m_state.setActiveTabView(m_side, view);
}

void PaneList::setColumnVisible(FileListColumn column, bool visible)
{
    if (column == FileListColumn::Name || column == FileListColumn::Folder)
        return;
    changeColumns([&](QList<ColumnState> &all) {
        all[fileListColumnPosition(all, column)].visible = visible;
    });
}

void PaneList::moveColumn(FileListColumn column, int position)
{
    if (column == FileListColumn::Name || column == FileListColumn::Folder)
        return;
    changeColumns([&](QList<ColumnState> &all) {
        const int from = fileListColumnPosition(all, column);
        all.move(from, std::clamp(position, 2, static_cast<int>(all.size()) - 1)); // after Name and Folder
    });
}

int PaneList::columnWidth(FileListColumn column) const
{
    const QList<ColumnState> all = columns();
    return all[fileListColumnPosition(all, column)].width;
}

void PaneList::setColumnWidth(FileListColumn column, int width)
{
    changeColumns([&](QList<ColumnState> &all) {
        all[fileListColumnPosition(all, column)].width =
            std::max(width, columnMinimumWidth(column));
    });
}

int PaneList::columnMinimumWidth(FileListColumn column) const
{
    return m_minimumWidths[static_cast<std::size_t>(column)];
}

void PaneList::setColumnMinimumWidth(FileListColumn column, int width)
{
    m_minimumWidths[static_cast<std::size_t>(column)] = std::max(0, width);
}

} // namespace duo::core
