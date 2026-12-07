#include "duo/core/tree/pane_tree.h"

#include "duo/core/targets/target_comparer.h"

#include <QPromise>
#include <QThreadPool>

#include <memory>

namespace duo::core {

PaneTree::PaneTree(WindowLayoutState &state, PaneSide side, ListSettings &settings,
                   const FolderSourceRegistry &registry, RootsFunction roots, QObject *parent)
    : QObject(parent)
    , m_state(state)
    , m_side(side)
    , m_model(registry)
    , m_rootsFunction(std::move(roots))
    , m_lastState(state.treeState(side))
{
    m_model.setShowHidden(settings.showHidden());
    connect(&settings, &ListSettings::showHiddenChanged, &m_model, &FolderTreeModel::setShowHidden);
    connect(&m_model, &FolderTreeModel::expandedPathsChanged, this, [this] {
        if (m_applying)
            return;
        const QStringList paths = m_model.expandedPaths();
        m_writtenExpanded = paths;
        changeState([&](TreeState &tree) { tree.expandedPaths = paths; });
    });
    connect(&m_model, &FolderTreeModel::selectionChanged, this, [this] {
        const QString path = m_model.selectedPath();
        changeState([&](TreeState &tree) { tree.selectedPath = path; });
    });
    connect(&m_rootsWatcher, &QFutureWatcher<QList<TreeRoot>>::finished, this, &PaneTree::onRoots);
    connect(&m_state, &WindowLayoutState::changed, this, &PaneTree::onLayoutChanged);
    connect(&m_state, &WindowLayoutState::treeStateChanged, this, [this](PaneSide changed) {
        if (changed != m_side)
            return;
        const TreeState &now = m_state.treeState(m_side);
        const bool shownOrWidth = now.visible != m_lastState.visible || now.width != m_lastState.width;
        m_lastState = now;
        if (shownOrWidth)
            emit stateChanged();
    });

    if (isVisible())
        start();
}

PaneTree::~PaneTree()
{
    m_rootsWatcher.setFuture({});
}

void PaneTree::changeState(const std::function<void(TreeState &)> &change)
{
    TreeState tree = m_state.treeState(m_side);
    change(tree);
    m_state.setTreeState(m_side, tree);
}

void PaneTree::setVisible(bool visible)
{
    changeState([&](TreeState &tree) { tree.visible = visible; });
    if (visible) {
        start();
        follow();
    }
}

void PaneTree::setWidth(int width)
{
    changeState([&](TreeState &tree) { tree.width = std::max(0, width); });
}

void PaneTree::start()
{
    if (m_started)
        return;
    m_started = true;
    auto promise = std::make_shared<QPromise<QList<TreeRoot>>>();
    m_rootsWatcher.setFuture(promise->future());
    promise->start();
    QThreadPool::globalInstance()->start([promise, roots = m_rootsFunction] {
        promise->addResult(roots ? roots() : QList<TreeRoot>{});
        promise->finish();
    });
}

void PaneTree::onRoots()
{
    QFuture<QList<TreeRoot>> future = m_rootsWatcher.future();
    m_roots = future.resultCount() > 0 ? future.result() : QList<TreeRoot>{};
    m_rootsReady = true;
    applyStoredState();
}

void PaneTree::applyStoredState()
{
    const TreeState stored = m_state.treeState(m_side);
    m_applying = true;
    m_model.setRoots(m_roots);
    m_applying = false;
    m_writtenExpanded = stored.expandedPaths;
    for (const QString &path : stored.expandedPaths)
        m_model.expandPath(path);
    m_followed.clear();
    follow();
}

void PaneTree::onLayoutChanged()
{
    const TreeState &now = m_state.treeState(m_side);
    const bool shownOrWidth = now.visible != m_lastState.visible || now.width != m_lastState.width;
    m_lastState = now;
    if (shownOrWidth)
        emit stateChanged(); // the panes were swapped
    if (isVisible())
        start(); // shown for the first time (swapped in from the other pane)
    if (!m_rootsReady)
        return;
    // Another state for this side (the panes were swapped): show it.
    if (m_state.treeState(m_side).expandedPaths != m_writtenExpanded)
        applyStoredState();
    else
        follow();
}

void PaneTree::follow()
{
    if (!m_rootsReady || !isVisible())
        return;
    const QString path = activeFolderPath(m_state.pane(m_side));
    if (path.isEmpty())
        return; // search, collection, ...: the tree stays as it is
    if (!m_followed.isEmpty() && TargetComparer::standard().pathsEqual(path, m_followed))
        return;
    m_followed = path;
    m_model.followPath(path);
}

void PaneTree::open(const QModelIndex &index)
{
    const QString path = index.data(FolderTreeModel::PathRole).toString();
    if (path.isEmpty())
        return;
    m_model.select(index);
    m_state.navigateActiveTab(m_side, FolderTarget{path});
}

bool PaneTree::openInNewTab(const QModelIndex &index, bool activate)
{
    const QString path = index.data(FolderTreeModel::PathRole).toString();
    return !path.isEmpty() && m_state.openInNewTab(m_side, FolderTarget{path}, activate);
}

} // namespace duo::core
