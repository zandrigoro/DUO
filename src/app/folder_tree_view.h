#pragma once

#include <QPersistentModelIndex>
#include <QTreeView>

#include <vector>

#include "duo/core/tree/pane_tree.h"

class QTimer;

namespace duo::app {
class CellPixmapCache;
}

namespace duo::app {

// The folder tree of one pane over the Core FolderTreeModel. Shows Core's state (expanded
// nodes, selected node, current path) and passes the user's actions on:
// a left click opens the folder in the pane's current tab; Up and Down move the selection
// without opening; Right expands, Left collapses or goes to the parent; Enter opens.
// One column as wide as the longest shown name (horizontal scroll bar, no eliding).
// The nodes on the path to the current folder get a soft background; links get a "↪" mark.
class FolderTreeView : public QTreeView
{
    Q_OBJECT

public:
    explicit FolderTreeView(core::PaneTree &tree, QWidget *parent = nullptr);

    // The width that shows every shown name whole (frame and scroll bar included).
    int contentWidth() const { return m_contentWidth; }

signals:
    void contentWidthChanged();

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    void drawBranches(QPainter *painter, const QRect &rect, const QModelIndex &index) const override;

private:
    void updateIndentation();
    void showSelection();
    void reveal(const QModelIndex &index);
    void scheduleMeasure();
    void measure();

    core::PaneTree &m_tree;
    core::FolderTreeModel *m_model;
    QTimer *m_measureTimer = nullptr;
    CellPixmapCache *m_cellCache = nullptr;
    // The width measurement in progress: the nodes being walked and the widest row so far.
    struct MeasureStep
    {
        QPersistentModelIndex parent;
        int depth = 0;
        int row = 0;
    };
    std::vector<MeasureStep> m_measureStack;
    int m_measureWidest = 0;
    int m_namesWidth = 0; // the widest row: indentation and text
    int m_contentWidth = 0;
    bool m_syncing = false;
    bool m_revealAfterMeasure = false;
};

} // namespace duo::app
