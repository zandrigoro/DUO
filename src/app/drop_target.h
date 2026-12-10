#pragma once

#include <QMimeData>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVariant>

#include "duo/core/actions/file_drag.h"

class QDropEvent;
class QWidget;

namespace duo::app {

class DropHint;

// The wish of the user (the keys) and of the program the files come from (what it offers).
core::DropWish dropWishOf(const QDropEvent &event);

// A part of the window where dragged files can be dropped into a folder (tasks 031 and 032): the
// lists, the tabs, the folder tree, the address segments. It takes the drag events of its widgets,
// asks Core what a drop would do (FileDrag), highlights the place and shows the hint at the mouse.
// Holding the drag over a place that "springs" for kSpringMs opens it (a tab, a closed tree node).
// Over the viewport of a scroll area, the area scrolls near its upper and lower edges, the faster
// the closer to the edge.
class DropTarget : public QObject
{
    Q_OBJECT

public:
    static constexpr int kSpringMs = 1000;
    // Logical pixels from the upper or the lower edge, as Qt's item views: less than a row, so the
    // last row shown can still take a drop without scrolling away.
    static constexpr int kScrollEdge = 16;
    static constexpr int kScrollMs = 40;

    // How many scroll steps a drag at height `y` of a view `height` high scrolls in kScrollMs: up
    // (negative) near the upper edge, down near the lower one, more the closer to the edge; 0 elsewhere.
    static int scrollStepsAt(int y, int height);

signals:
    // Files were dropped; the result is not Started when there was nothing to start.
    void dropped(const core::PasteResult &result);

protected:
    struct Spot
    {
        QString folder;       // where a drop puts the files; empty: nothing can be dropped here
        QString name;         // for the hint ("Move into «name»"); empty: just "Move"
        QVariant mark;        // what mark() highlights while a drop is allowed
        bool springs = false; // holding the drag here calls spring(mark)
    };

    DropTarget(core::FileDrag &drag, QObject *parent);
    // Takes the drags over `surface`.
    void watch(QWidget &surface);

    virtual Spot spotAt(QWidget &surface, const QPoint &position) = 0;
    // A null `key`: nothing is highlighted.
    virtual void mark(const QVariant &key) = 0;
    virtual void spring(const QVariant &key) { Q_UNUSED(key); }

    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    // The place under the mouse now (after a move, or when the view scrolled under it).
    core::DropEffect follow();
    void end();
    void scrollNearEdge();

    core::FileDrag &m_drag;
    QPointer<DropHint> m_hint;
    QPointer<const QMimeData> m_data; // of the drag over the surface
    QPointer<QWidget> m_surface;
    QPoint m_position; // in m_surface
    core::DropWish m_wish;
    QVariant m_springKey;
    QTimer m_springTimer;
    QTimer m_scrollTimer;
};

} // namespace duo::app
