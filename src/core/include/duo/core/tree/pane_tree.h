#pragma once

#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/tree/folder_tree_model.h"
#include "duo/core/tree/folder_tree_roots.h"

#include <QFutureWatcher>
#include <QObject>

#include <functional>

namespace duo::core {

// The folder tree of one pane: its model and its state (shown, width, expanded branches,
// selected node), which lives in the pane's TreeState (shared by all tabs of the pane).
// Nothing is read until the tree is shown for the first time; then the roots are read on a
// worker thread and the stored expanded branches are restored.
// While shown, the tree follows the folder of the pane's active tab (on start, after a
// navigation, on a tab switch); when the active tab shows no folder, the tree stays as it is.
// The window only shows it and passes the user's actions on.
class PaneTree : public QObject
{
    Q_OBJECT

public:
    // Called on a worker thread.
    using RootsFunction = std::function<QList<TreeRoot>()>;

    // registry must outlive this object.
    PaneTree(WindowLayoutState &state, PaneSide side, ListSettings &settings,
             const FolderSourceRegistry &registry, RootsFunction roots = currentFolderTreeRoots,
             QObject *parent = nullptr);
    ~PaneTree() override;

    PaneSide side() const { return m_side; }
    FolderTreeModel *model() { return &m_model; }
    const FolderTreeModel *model() const { return &m_model; }

    bool isVisible() const { return m_state.treeState(m_side).visible; }
    void setVisible(bool visible);
    void toggleVisible() { setVisible(!isVisible()); }

    // Width set by the user, in pixels; 0 = automatic.
    int width() const { return m_state.treeState(m_side).width; }
    void setWidth(int width);

    // Opens the node's folder in the pane's current tab.
    void open(const QModelIndex &index);
    // Opens the node's folder in a new tab after the active one (Ctrl+click, middle click),
    // in front only when `activate`. The tree's selection follows only when it is activated.
    bool openInNewTab(const QModelIndex &index, bool activate);
    // The user moved the selection (no navigation).
    void select(const QModelIndex &index) { m_model.select(index); }

    // The roots have arrived and the model shows them.
    bool hasRoots() const { return m_rootsReady; }

signals:
    // Shown or width changed (also when the panes were swapped).
    void stateChanged();

private:
    void start();
    void onRoots();
    void applyStoredState();
    void onLayoutChanged();
    void follow();
    void changeState(const std::function<void(TreeState &)> &change);

    WindowLayoutState &m_state;
    PaneSide m_side;
    FolderTreeModel m_model;
    RootsFunction m_rootsFunction;
    QFutureWatcher<QList<TreeRoot>> m_rootsWatcher;
    QList<TreeRoot> m_roots;
    bool m_started = false;
    bool m_rootsReady = false;
    bool m_applying = false;
    QStringList m_writtenExpanded; // what this object last wrote to (or applied from) the state
    QString m_followed;
    TreeState m_lastState;
};

} // namespace duo::core
