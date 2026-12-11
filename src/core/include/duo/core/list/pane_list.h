#pragma once

#include "duo/core/targets/path_set.h"
#include "duo/core/folders/folder_source.h"
#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/file_list_model.h"
#include "duo/core/list/folder_refresh.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/platform/folder_watcher.h"
#include "duo/core/search/subfolder_search.h"

#include <QFuture>
#include <QFutureWatcher>
#include <QLocale>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QTimer>
#include <QUuid>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace duo::core {

// The result of reading a folder and preparing it for sorting (on a worker thread).
struct PreparedRead
{
    std::optional<UnavailableReason> unavailable;
    PreparedListing listing;
    // A re-read: what changed against the rows shown when it started.
    ListingDiff diff;
    // The root of the folder's volume (when the folder was there).
    QString volumeRoot;
    // A re-read (or a first read of a tab just shown) that found the folder gone: what to do.
    std::optional<VanishedFolderPlan> vanished;
};

// The list of one pane: follows the pane's active tab, reads its folder in the background and
// fills the FileListModel. When the tab moves out of a folder to one that contains it (up,
// back, a tree click), the folder it came out of is focused after the read; otherwise the
// first row. Sort and columns (shown, order, widths) are kept in the tab's
// ViewState (in memory).
//
// Refresh (task 015). The shown folder is watched (platform::FolderWatcher) while it is the
// active tab's folder; the watch moves with the tab. The watcher's signals are only hints:
// the list is always read again and merged by difference (FileListModel::applyRefresh), so
// selection, focus and scrolling stay. Hints are coalesced: the re-read starts when no hint
// has come for kCoalesceMs, but no later than kMaxHintDelayMs after the first unanswered hint
// (so a burst of thousands of changes gives one or two re-reads, and a folder that changes
// all the time is still shown); never while a read runs, and one more re-read follows a read
// during which hints came. Between the end of one read and the start of the next one there
// are always at least kCoalesceMs. A watcher failure (lost changes, an error) is a hint too;
// the folder is watched anew after the next read. refresh() (Ctrl+R, the refresh button)
// reads again on demand. A read that runs longer than kLongReadMs can be stopped.
//
// When a re-read finds the shown folder gone, the same tab moves to the nearest existing
// parent (one history entry; the child on the way to the vanished folder is focused when it
// is there) and vanishedNotice() says so for kNoticeMs or until the next navigation. When the
// volume itself is gone (drive removed, not ready), the pane stays: Unavailable with
// waitingForVolume(), keeping its rows, and it reads again every kVolumeRetryMs.
//
// Tabs (task 016). Each tab keeps its own place: when another tab becomes active, the focused
// item and the scroll position of the tab left are kept in its ViewState
// (WindowLayoutState::rememberTabPlace) and the last listing of that tab is kept here (the
// kKeptListings tabs used last). Coming back to a tab whose listing is kept shows it at once
// (Ready, no "Reading", its focused item and scroll position) and then reads the folder again
// in the background, merged by difference like a refresh: the tab was not watched while it was
// not active, and that read changes nothing on screen when nothing changed. A tab without a kept
// listing is read as usual, its focused item focused after the read.
//
// Restore (task 017). A tab that is shown after another one (and the first tab at start)
// whose folder no longer exists is handled as a re-read that finds the folder gone: the
// nearest existing parent with the vanished-folder message, or "drive unavailable" and
// waiting when its volume is gone. A move in the same tab to a missing folder only shows
// the reason, as before.
//
// Search (task 035). Each tab has a search field and an "in subfolders" tick; they live in
// memory while DUO runs (never saved). The text narrows the rows shown to the names that match
// (FileListModel::setNameFilter); going to another folder in the tab clears it, the tick stays.
// With the tick on and some text, the tab shows search results instead of the folder: every
// item of the folder and its subfolders whose name matches (SubfolderSearch), added in batches
// as they are found (merged like a refresh: focus, selection and scroll stay), with the status
// Ready, so the results are a normal list (FolderItem::folder says where each one is). The
// folder is not watched meanwhile; refresh() searches again. A change of the text restarts the
// search kSearchPauseMs after the last key (the old one stops at once); the tick starts it at
// once. Items DUO deletes, moves or renames update their rows (resultsMayHaveChanged(),
// resultRenamed()); other changes on the disk do not. Untick, clear the text or go to another
// folder: the tab shows its folder again.
//
// Results stay per tab (task 036): when another tab becomes active, the results tab keeps its
// list, focus, selection and scroll position, and a search that runs goes on (its finds wait
// until the tab is shown again). Coming back shows them at once and does not search again;
// only refresh(), new text or the tick start a new walk.
//
// Filters by column (task 036): each tab has one ColumnFilters (in memory, never saved). They
// stay when the tab goes to another folder and narrow the folder list and the results alike
// (FileListModel::setColumnFilters). The Folder filter exists only while results are shown:
// leaving the results clears it.
//
// The window only shows it and passes the user's actions on.
class PaneList : public QObject
{
    Q_OBJECT

public:
    enum class Status {
        NoFolder,    // the active tab shows nothing that can be listed
        Reading,     // readProgress() objects read so far
        Ready,
        Unavailable, // unavailableReason() says why
        Stopped,     // the user stopped the first read of the folder (stop())
    };

    // What the vanished-folder message says.
    struct VanishedNotice
    {
        QString folderName; // the name of the folder that is gone
        QString openedPath; // the folder shown instead
    };

    static constexpr int kCoalesceMs = 300;
    static constexpr int kMaxHintDelayMs = 2000;
    static constexpr int kLongReadMs = 300;
    static constexpr int kVolumeRetryMs = 2000;
    static constexpr int kNoticeMs = 10000;
    static constexpr int kKeptListings = 8;
    static constexpr int kSearchPauseMs = 300;

    // The search in subfolders of the shown tab.
    enum class SearchState {
        None,    // the tab shows its folder
        Running, // results come in
        Done,
        Stopped, // by the user (stop())
    };

    // registry must outlive this object. The first read starts in the constructor.
    PaneList(WindowLayoutState &state, PaneSide side, ListSettings &settings,
             const FolderSourceRegistry &registry, QObject *parent = nullptr);
    // Cancels a running read ("pane closed").
    ~PaneList() override;

    PaneSide side() const { return m_side; }
    ListSettings &settings() const { return m_settings; }
    const FolderSourceRegistry &registry() const { return m_registry; }
    FileListModel *model() { return &m_model; }
    const FileListModel *model() const { return &m_model; }

    Status status() const { return m_status; }
    qsizetype readProgress() const { return m_progress; }
    std::optional<UnavailableReason> unavailableReason() const { return m_reason; }
    // The folder being shown (the active tab's folder path; empty for other targets).
    QString folderPath() const;

    // Reads the shown folder again (Ctrl+R, the refresh button): a re-read merged by
    // difference. After an unavailable folder or a stopped read: a new first read. Nothing
    // while a read runs or when no folder is shown.
    void refresh();
    // A read is running (a first read or a re-read).
    bool isReading() const { return m_running.has_value(); }
    // The running read has taken longer than kLongReadMs, or a search in subfolders runs:
    // the window offers Stop.
    bool canStop() const { return m_longRead || m_searchState == SearchState::Running; }
    // Cancels the running read. A re-read: the list stays as it was shown. A first read:
    // Status::Stopped with no rows. A running search in subfolders: SearchState::Stopped, the
    // results found so far stay.
    void stop();
    // The shown folder's volume is gone; the pane waits for it (status Unavailable).
    bool waitingForVolume() const { return m_waitingForVolume; }

    // The next move of the active tab treats a missing folder as vanished (the nearest
    // existing parent with the message), as a tab shown after another one does. Set around a
    // move to a remembered place (the history journal, task 018).
    void setFollowVanishedOnNextMove(bool follow) { m_followVanishedNextMove = follow; }

    // --- Rename, new folder, delete (task 022).

    // Reads the shown folder again soon: now, or after the read that runs (what it finds may
    // be older than the change).
    void refreshAfterChange();
    // DUO renamed the item `oldName` of the shown folder: the re-read keeps its selection.
    void itemRenamed(const QString &oldName, const QString &newName);
    // DUO renamed the shown folder or one above it: the pane goes on with the same rows under
    // the new path. Called before the state's tabs follow (WindowLayoutState::renameFolder).
    void folderRenamed(const QString &from, const QString &to);
    // Folders that are being renamed or deleted: while the shown folder is one of them or
    // inside one, it is not watched (on Windows an open watch stands in the way). When that
    // ends, it is watched and read again.
    void setHeldFolders(const PathSet &paths);

    // The vanished-folder message, while it is shown.
    const std::optional<VanishedNotice> &vanishedNotice() const { return m_notice; }
    void dismissVanishedNotice();

    // How folders are watched (default: platform::createFolderWatcher) and how volumes are
    // checked (default: VolumeChecks::system()). For tests; the current folder is watched
    // anew with the new factory.
    void setWatcherFactory(platform::FolderWatcherFactory factory);
    void setVolumeChecks(VolumeChecks checks) { m_volumeChecks = std::move(checks); }
    // The watcher of the shown folder (nullptr when nothing is watched). For tests.
    const platform::FolderWatcher *watcher() const { return m_watcher.get(); }
    // Number of reads started so far, first reads and re-reads. For tests and probes.
    int readsStarted() const { return m_readsStarted; }

    // Puts the focus on the item called `name` in the shown folder: now when the list is
    // ready, after the read when it is still being read. Nothing when there is no such item.
    void focusItemNamed(const QString &name);

    // The scroll position of the shown view (the views report it; no notification). Kept in
    // the tab's ViewState when another tab becomes active.
    void setScrollOffset(int offset) { m_scrollOffset = offset; }
    // The scroll position to give the view after the rows of a tab switch are shown, once:
    // returns it and forgets it. Empty when there is none (then the focused row is shown).
    std::optional<int> takeScrollToRestore() { return std::exchange(m_scrollToRestore, {}); }
    // Keeps the shown tab's focused item and scroll position in its ViewState
    // (WindowLayoutState::rememberTabPlace), as when another tab becomes active; nothing while
    // the folder is being read. Called before the state is saved.
    void rememberShownPlace();
    // Number of kept listings (for tests).
    int keptListingCount() const { return static_cast<int>(m_kept.size()); }

    // The alphabet for sorting names (default: the system locale). Used by the next read.
    void setCollationLocale(const QLocale &locale) { m_collationLocale = locale; }

    // A click on a column header: sorts by that column ascending, or reverses the direction
    // when it is already the sort column. Stored in the tab's ViewState.
    void sortBy(FileListColumn column);

    // The active tab's columns: all of them, in its order, with visibility and width (see
    // completeFileListColumns). Name is always first and shown.
    QList<ColumnState> columns() const;
    bool isColumnVisible(FileListColumn column) const;
    // Shows or hides a column. Name cannot be hidden, Folder follows the search (ignored).
    void setColumnVisible(FileListColumn column, bool visible);
    // Moves a column to `position` in columns(). Name stays first and Folder second: moving
    // them is ignored and a position before 2 means 2.
    void moveColumn(FileListColumn column, int position);

    // Width chosen by the user, stored in the tab's ViewState; 0 = not set (view default).
    int columnWidth(FileListColumn column) const;
    // Sets the width, never below the column's minimum width.
    void setColumnWidth(FileListColumn column, int width);

    // The narrowest a column may be, in pixels (the app measures it from the font and the
    // locale; 0 = no minimum). A rule for this pane's views; not stored in the tab.
    int columnMinimumWidth(FileListColumn column) const;
    void setColumnMinimumWidth(FileListColumn column, int width);

    // --- Search (task 035; see the class comment). All of it belongs to the active tab.

    // The search row is shown (the lens button, Ctrl+F). Hiding it clears the text.
    bool searchRowShown() const { return search().rowShown; }
    void setSearchRowShown(bool shown);
    const QString &searchText() const { return search().text; }
    void setSearchText(const QString &text);
    bool searchInSubfolders() const { return search().inSubfolders; }
    void setSearchInSubfolders(bool on);
    // The tab shows search results (the tick is on, there is text, the tab shows a folder).
    bool showsResults() const { return m_searchState != SearchState::None; }
    SearchState searchState() const { return m_searchState; }
    // Of the running or last search: folders looked through, items found, folders that could
    // not be read.
    qint64 searchedFolders() const { return m_search->foldersRead(); }
    qint64 foundCount() const { return m_search->foundCount(); }
    qint64 unreadableFolders() const { return m_search->unreadable(); }
    // The search, for tests.
    const SubfolderSearch &subfolderSearch() const { return *m_search; }
    // Walks started so far (all tabs). For tests.
    int searchesStarted() const { return m_searchesStarted; }
    // How every walk tells the device of a folder (default: platform::folderDeviceId). For tests.
    void setDeviceIdForSearch(SubfolderSearch::DeviceId deviceId);

    // --- Filters by column (task 036; see the class comment), of the active tab.

    // The columns the Filters menu offers, in their order: Name, Ext, Size, Modified, Created,
    // Accessed, Attributes, and Folder while results are shown.
    QList<FileListColumn> filterColumns() const;
    const ColumnFilters &columnFilters() const { return search().filters; }
    void setColumnFilter(FileListColumn column, const ColumnFilter &filter);
    void clearColumnFilters();
    // The options of a column's filter with their counts (FileListModel::filterEntries), with
    // today's date for the date groups.
    std::vector<FileListModel::FilterEntry> filterEntries(FileListColumn column);
    // A task of the transfer queue has ended (DUO copied, moved or deleted something): search
    // results whose items are gone lose their rows. Nothing without results.
    void resultsMayHaveChanged();
    // DUO renamed `from` to `to` (absolute paths): a result that is it, or inside it, follows.
    void resultRenamed(const QString &from, const QString &to);

    // Table or icons, from the active tab's ViewState. Changes come with viewChanged().
    ViewMode viewMode() const { return m_state.activeTabViewMode(m_side); }
    // The view mode button: table <-> icons, stored in the tab's ViewState.
    void toggleViewMode() { m_state.toggleActiveTabViewMode(m_side); }

signals:
    // Status, progress or counts changed.
    void statusChanged();
    // The shown view state changed: another tab, or its sort, columns or view mode.
    // Once per real change; never for a change that changes nothing.
    void viewChanged();
    // canStop() changed.
    void canStopChanged();
    // vanishedNotice() appeared or went away.
    void vanishedNoticeChanged();
    // The search row, text, tick, state or counts changed.
    void searchChanged();
    // A place is shown in this pane (task 018, the history journal): the first time the
    // folder of a move, of another tab or of the start is listed. Not for a folder that could
    // not be read (it does not exist, its drive is unavailable: the place shown instead, the
    // nearest existing parent, is announced), and not for a re-read of the same place.
    void placeShown(const duo::core::Target &target);

private:
    // The results of a tab while another tab is shown.
    struct ParkedResults
    {
        Target target; // where the search started
        std::unique_ptr<SubfolderSearch> search;
        PreparedListing listing;
        FileListModel::Place place;
        int scrollOffset = 0;
        SearchState state = SearchState::Done;
    };
    struct TabSearch
    {
        bool rowShown = false;
        QString text;
        bool inSubfolders = false;
        ColumnFilters filters;
        std::shared_ptr<ParkedResults> parked;
    };
    const TabSearch &search() const;
    TabSearch *activeSearch();
    // The filters of the tab as the model applies them (no Folder filter without results).
    void applyFilters();
    // A new walker, connected (the old one is stopped).
    void replaceSearch();
    // Keeps the shown results in the tab's TabSearch (keepLeavingTab).
    void parkResults();
    // Shows the kept results of `tab` when there are some for its target; true when it did.
    bool restoreParkedResults(const Tab &tab);
    // Forgets the searches of tabs that are gone.
    void dropClosedTabs();
    // Puts the model and the search where the active tab's search says (filter or results).
    // `restartNow`: a running search starts again at once, not after the pause.
    void applySearch(bool restartNow);
    void startSearch();
    void leaveResults();
    void onSearchFound();
    void onSearchFinished();
    void stopSearch();
    void mergeFound();
    void onMerged();
    // Looks at every result again on a worker thread (after the running merge); `renames`
    // (relative paths) are applied first.
    void recheckResults(QList<ReportedRename> renames = {});

    void syncWithTab();
    // Keeps the place and the listing of the tab that is being left.
    void keepLeavingTab();
    // Shows the kept listing of `tab` when there is one for its target; true when it did.
    bool showKeptListing(const Tab &tab);
    void applyTabView();
    enum class ReadKind {
        First,   // the folder's rows are replaced (Status::Reading)
        Refresh, // merged by difference into the rows shown
    };

    void startRead(const Target &target, bool followVanished);
    // A read found the folder gone (PreparedRead::vanished): moves to the parent or waits
    // for the volume. False when there is nothing of that kind to do.
    bool applyVanished(const PreparedRead &prepared);
    void beginRead(ReadKind kind);
    void startRefresh();
    void cancelRead();
    void setLongRead(bool longRead);
    void onReadProgress(int value);
    void onPrepared();
    void applyRefreshResult(PreparedRead prepared);
    void watchFolder();
    bool isHeld() const;
    void onHint();
    void scheduleRefresh();
    void setNotice(std::optional<VanishedNotice> notice);
    // Emits placeShown() for the loaded target once, when it is first listed.
    void announcePlace();
    ViewState currentView() const;
    // Applies `change` to the complete column list; stores it only if that changes something.
    void changeColumns(const std::function<void(QList<ColumnState> &)> &change);

    WindowLayoutState &m_state;
    PaneSide m_side;
    ListSettings &m_settings;
    const FolderSourceRegistry &m_registry;
    FileListModel m_model;
    QLocale m_collationLocale = QLocale();
    std::array<int, kFileListColumnCount> m_minimumWidths{};

    // What is loaded: the tab and its target when the read started.
    std::optional<QUuid> m_tabId;
    std::optional<Target> m_target;

    std::unique_ptr<FolderSource> m_source;
    QFuture<FolderReadResult> m_readFuture;
    QFuture<PreparedRead> m_preparedFuture;
    QFutureWatcher<FolderReadResult> m_readWatcher;
    QFutureWatcher<PreparedRead> m_preparedWatcher;

    // The item to focus when the running read is done (see syncWithTab); empty = first row.
    QString m_focusAfterRead;
    // The loaded target has not been announced with placeShown() yet.
    bool m_placeToAnnounce = false;

    std::optional<ReadKind> m_running;
    // The running first read treats a missing folder as vanished (see the class comment).
    bool m_followVanished = false;
    bool m_followVanishedNextMove = false;
    bool m_longRead = false;
    QTimer m_longReadTimer;
    int m_readsStarted = 0;

    platform::FolderWatcherFactory m_watcherFactory;
    std::unique_ptr<platform::FolderWatcher> m_watcher;
    bool m_watcherFailed = false;
    PathSet m_heldFolders;
    bool m_dirty = false; // a hint came that no read has answered yet
    QList<ReportedRename> m_renames; // reported since the running or last read started
    QTimer m_hintTimer;
    QElapsedTimer m_firstHint; // since the first hint no read has answered

    VolumeChecks m_volumeChecks = VolumeChecks::system();
    QString m_volumeRoot; // of the shown folder, from its last read
    bool m_waitingForVolume = false;
    QTimer m_volumeRetryTimer;

    std::optional<VanishedNotice> m_notice;
    QTimer m_noticeTimer;

    // The last listing of the tabs used last, newest first (see the class comment).
    struct KeptListing
    {
        QUuid tabId;
        Target target;
        PreparedListing listing;
        QString volumeRoot;
    };
    std::vector<KeptListing> m_kept;
    int m_scrollOffset = 0;
    std::optional<int> m_scrollToRestore;

    // Search (task 035).
    QHash<QUuid, TabSearch> m_searches;
    SearchState m_searchState = SearchState::None;
    std::unique_ptr<SubfolderSearch> m_search;
    SubfolderSearch::DeviceId m_deviceId;
    int m_searchesStarted = 0;
    QTimer m_searchPause;
    QList<FolderItem> m_foundWaiting; // taken from the search, not in the model yet
    QFuture<PreparedRead> m_mergeFuture; // the model's items and the new ones, prepared
    QFutureWatcher<PreparedRead> m_mergeWatcher;
    quint64 m_resultsGeneration = 0; // a new search: older merges are dropped
    bool m_recheckWanted = false;
    QList<ReportedRename> m_recheckRenames;

    Status m_status = Status::NoFolder;
    qsizetype m_progress = 0;
    std::optional<UnavailableReason> m_reason;
};

} // namespace duo::core
