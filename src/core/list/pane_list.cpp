#include "duo/core/list/pane_list.h"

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

    m_tabId = tabId;
    applyTabView();
    if (tab) {
        startRead(tab->target());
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
        m_model.setListing(std::move(prepared.listing));
    }
    emit statusChanged();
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

int PaneList::columnWidth(FileListColumn column) const
{
    const QString id = fileListColumnId(column);
    for (const ColumnState &state : currentView().columns) {
        if (state.id == id)
            return state.width;
    }
    return 0;
}

void PaneList::setColumnWidth(FileListColumn column, int width)
{
    ViewState view = currentView();
    const QString id = fileListColumnId(column);
    auto it = std::find_if(view.columns.begin(), view.columns.end(),
                           [&](const ColumnState &state) { return state.id == id; });
    if (it == view.columns.end())
        it = view.columns.insert(view.columns.end(), ColumnState{id, 0, true});
    it->width = width;
    m_state.setActiveTabView(m_side, view); // emits nothing when the width is the same
}

} // namespace duo::core
