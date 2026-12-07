#include "duo/core/list/pane_list.h"

#include "duo/core/list/file_list_columns.h"

#include "duo/core/platform/path_case.h"
#include "duo/core/targets/target_comparer.h"

#include <QThreadPool>

#include <algorithm>

namespace duo::core {

PaneList::PaneList(WindowLayoutState &state, PaneSide side, ListSettings &settings,
                   const FolderSourceRegistry &registry, QObject *parent)
    : QObject(parent)
    , m_state(state)
    , m_side(side)
    , m_settings(settings)
    , m_registry(registry)
{
    m_model.setShowHidden(m_settings.showHidden());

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
        emit statusChanged(); // the counts changed
    });

    syncWithTab();
}

PaneList::~PaneList()
{
    cancelRead();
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

    // Coming out of a folder in the same tab: focus the folder it came out of (the first one
    // below the new folder on the way back to the old one).
    QString focus;
    if (tab && tabId == m_tabId) {
        const FolderTarget *next = tab->target().as<FolderTarget>();
        const QString previous = folderPath();
        if (next && !previous.isEmpty())
            focus = TargetComparer::standard().firstSegmentBelow(next->path, previous);
    }

    m_tabId = tabId;
    applyTabView();
    if (tab) {
        startRead(tab->target());
        m_focusAfterRead = focus;
    } else {
        cancelRead();
        m_target.reset();
        m_model.clear();
        m_status = Status::NoFolder;
        emit statusChanged();
    }
}

void PaneList::applyTabView()
{
    m_model.setSort(currentView().sort);
    emit viewChanged();
}

void PaneList::startRead(const Target &target)
{
    cancelRead();
    m_target = target;
    m_focusAfterRead.clear();
    m_model.clear();
    m_progress = 0;
    m_reason.reset();

    m_source = m_registry.open(target);
    if (!m_source) {
        m_status = Status::NoFolder;
        emit statusChanged();
        return;
    }

    m_status = Status::Reading;
    m_readFuture = m_source->read();
    m_preparedFuture = m_readFuture.then(
        QThreadPool::globalInstance(), [locale = m_collationLocale](FolderReadResult result) {
            PreparedRead prepared;
            if (result.isAvailable())
                prepared.listing = prepareListing(result.itemList(), locale);
            else
                prepared.unavailable = result.reason();
            return prepared;
        });
    m_readWatcher.setFuture(m_readFuture);
    m_preparedWatcher.setFuture(m_preparedFuture);
    emit statusChanged();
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
    if (m_status != Status::Reading || future.isCanceled() || future.resultCount() == 0)
        return;
    // Taken, not copied: the rows must not stay shared with the future (a shared list would be
    // copied on the first write).
    PreparedRead prepared = future.takeResult();
    future = {};
    m_readWatcher.setFuture({});
    m_preparedWatcher.setFuture({});
    m_readFuture = {};
    m_preparedFuture = {};
    m_source.reset();

    if (prepared.unavailable) {
        m_status = Status::Unavailable;
        m_reason = prepared.unavailable;
        m_model.clear();
    } else {
        m_status = Status::Ready;
        m_progress = prepared.listing.items.size();
        m_model.setListing(std::move(prepared.listing), m_focusAfterRead,
                           platform::defaultPathCaseSensitivity(folderPath()));
    }
    emit statusChanged();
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
    return completeFileListColumns(currentView().columns);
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
    if (column == FileListColumn::Name)
        return;
    changeColumns([&](QList<ColumnState> &all) {
        all[fileListColumnPosition(all, column)].visible = visible;
    });
}

void PaneList::moveColumn(FileListColumn column, int position)
{
    if (column == FileListColumn::Name)
        return;
    changeColumns([&](QList<ColumnState> &all) {
        const int from = fileListColumnPosition(all, column);
        all.move(from, std::clamp(position, 1, static_cast<int>(all.size()) - 1));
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
