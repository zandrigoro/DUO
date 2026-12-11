#pragma once

#include <QAbstractItemView>
#include <QApplication>
#include <QItemSelection>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPersistentModelIndex>
#include <QRubberBand>
#include <QScrollBar>
#include <QTimer>
#include <QTreeView>
#include <QHeaderView>

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <optional>
#include <type_traits>

#include "duo/core/list/pane_list.h"
#include "navigation_keys.h"

namespace duo::app {

// The selection of several items (task 023), the same for the table (Base = QTreeView) and the
// icons (QListView): the mouse and the keys go to Core's one selection (FileListModel), and the
// view shows that. The rules are in Core; here is only which press means which of them.
//
// Qt's own selection of the view does not decide anything: selectionCommand() keeps it as it is.
// With 100,000 files a scattered selection (a half of them after another sort) would be tens of
// thousands of ranges, which Qt searches one by one for every painted cell. So the cells ask
// Core (drawRow, TileDelegate), and Qt's selection is only a copy for screen readers, made
// while it is small.
template<class Base>
class SelectingView : public Base
{
public:
    // The view gets the keyboard's row and the selection as Core has them.
    void followSelection()
    {
        if (m_list.viewMode() != m_viewMode)
            return; // the other view is shown; this one follows when it is
        followFocusedRow();
        copySelection();
        this->viewport()->update();
    }

    // The mouse drags the selected items, seized at the item of this row (task 031). Returns when the
    // drag is over.
    std::function<void(int row)> onDrag;

    // The row a drag would drop into, painted with a frame; -1: none.
    void setDropRow(int row)
    {
        if (row == dropRow())
            return;
        m_dropRow = row < 0 ? QModelIndex() : m_list.model()->index(row, m_column);
        this->viewport()->update();
    }
    int dropRow() const { return m_dropRow.isValid() ? m_dropRow.row() : -1; }

    // A row of `height` above the rows, under the header (task 034: the name of a new file before
    // it exists). The view keeps room for it, so no row is covered; the strip is a child of the
    // view, outside its viewport. Another call replaces it; hidePlaceholderRow() takes it away.
    QWidget *showPlaceholderRow(int height)
    {
        hidePlaceholderRow();
        m_placeholder = new QWidget(this);
        m_placeholder->setObjectName(QStringLiteral("placeholderRow"));
        m_placeholder->setAutoFillBackground(true);
        m_placeholder->setBackgroundRole(QPalette::Base);
        m_placeholderHeight = height;
        updateGeometries();
        m_placeholder->show();
        return m_placeholder;
    }
    void hidePlaceholderRow()
    {
        if (!m_placeholder)
            return;
        m_placeholder->hide();
        m_placeholder->deleteLater();
        m_placeholder = nullptr;
        m_placeholderHeight = 0;
        updateGeometries();
    }
    QWidget *placeholderRow() const { return m_placeholder; }

protected:
    using Mode = core::FileListModel::SelectMode;

    void updateGeometries() override
    {
        if (m_placing)
            return; // the margins below resize the viewport, which comes back here
        m_placing = true;
        Base::updateGeometries(); // the table puts its header over the rows here
        int top = 0;
        if constexpr (std::is_base_of_v<QTreeView, Base>) {
            if (!this->header()->isHidden())
                top = this->header()->sizeHint().height();
        }
        this->setViewportMargins(0, top + m_placeholderHeight, 0, 0);
        if (m_placeholder) {
            const QRect rows = this->viewport()->geometry();
            m_placeholder->setGeometry(rows.left(), rows.top() - m_placeholderHeight, rows.width(),
                                       m_placeholderHeight);
        }
        m_placing = false;
    }

    SelectingView(core::PaneList &list, core::ViewMode viewMode, int column, QWidget *parent)
        : Base(parent)
        , m_list(list)
        , m_viewMode(viewMode)
        , m_column(column)
    {
        this->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_bandScroll.setInterval(kBandScrollMs);
        QObject::connect(&m_bandScroll, &QTimer::timeout, this, [this] { scrollWithBand(); });
    }

    // After setModel().
    void connectSelection()
    {
        QObject::connect(this->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
                         [this](const QModelIndex &current) {
                             if (!m_followingFocus)
                                 m_list.model()->setFocusedRow(current.isValid() ? current.row() : -1);
                         });
        QObject::connect(m_list.model(), &core::FileListModel::selectionChanged, this,
                         [this] { followSelection(); });
        QObject::connect(m_list.model(), &core::FileListModel::cutChanged, this,
                         [this] { this->viewport()->update(); });
    }

    // As `change`, but the list does not scroll to the new current row.
    template<class Change>
    void withoutScrolling(const Change &change)
    {
        const bool scroll = this->hasAutoScroll();
        this->setAutoScroll(false);
        change();
        this->setAutoScroll(scroll);
    }

    // The rows that `area` touches, as runs in order. `area` is in contents coordinates: those
    // of the viewport plus the scroll offsets.
    virtual QList<core::FileListModel::RowRun> rowsIn(const QRect &area) const = 0;

    QItemSelectionModel::SelectionFlags selectionCommand(const QModelIndex &,
                                                         const QEvent *) const override
    {
        return QItemSelectionModel::NoUpdate;
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        endBand();
        forgetPress();
        const QModelIndex index = this->indexAt(event->position().toPoint());
        Base::mousePressEvent(event); // the current index, pressed(), the double-click
        core::FileListModel *model = m_list.model();
        const bool ctrl = event->modifiers() & Qt::ControlModifier;
        const bool shift = event->modifiers() & Qt::ShiftModifier;
        if (event->button() == Qt::RightButton) {
            // The menu (a later task) is for the selection; an item outside it is selected first.
            if (index.isValid() && !model->isRowSelected(index.row()))
                withoutScrolling([&] { model->selectRow(index.row(), Mode::Only); });
        } else if (event->button() == Qt::LeftButton && index.isValid()) {
            const Mode mode = shift ? (ctrl ? Mode::AddRange : Mode::Range)
                                    : (ctrl ? Mode::Toggle : Mode::Only);
            m_pressed = index;
            m_pressPosition = event->position().toPoint();
            // A selected item may be the start of a drag of all of them: a click is what is released.
            if (!shift && model->isRowSelected(index.row()) && (ctrl || model->selection().items > 1))
                m_selectOnRelease = mode;
            else
                withoutScrolling([&] { model->selectRow(index.row(), mode); });
        } else if (event->button() == Qt::LeftButton) {
            m_bandOrigin = event->position().toPoint() + scrollOffset();
            m_bandKeeps = ctrl;
            if (!ctrl)
                model->clearSelection();
        }
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        // Two quick clicks with Ctrl or Shift are two clicks: they open nothing. Nor does the
        // right button: it must not start a program (task 027).
        if (event->button() != Qt::LeftButton
            || event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier))
            mousePressEvent(event);
        else
            Base::mouseDoubleClickEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!(event->buttons() & Qt::LeftButton)) {
            endBand(); // its release went elsewhere
            forgetPress();
            Base::mouseMoveEvent(event);
            return;
        }
        if (m_pressed.isValid() && onDrag
            && (event->position().toPoint() - m_pressPosition).manhattanLength()
                   >= QApplication::startDragDistance()) {
            const int row = m_pressed.row();
            forgetPress();
            onDrag(row);
            return;
        }
        if (!m_bandOrigin)
            return;
        m_bandEnd = event->position().toPoint();
        if (!m_band) {
            if ((m_bandEnd + scrollOffset() - *m_bandOrigin).manhattanLength()
                < QApplication::startDragDistance())
                return;
            m_list.model()->beginBand(m_bandKeeps);
            m_band = new QRubberBand(QRubberBand::Rectangle, this->viewport());
            m_band->show();
            m_bandScroll.start();
        }
        updateBand();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            endBand();
            if (m_selectOnRelease && m_pressed.isValid())
                withoutScrolling([&] { m_list.model()->selectRow(m_pressed.row(), *m_selectOnRelease); });
            forgetPress();
        }
        Base::mouseReleaseEvent(event);
    }

    void hideEvent(QHideEvent *event) override
    {
        endBand();
        forgetPress();
        Base::hideEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        core::FileListModel *model = m_list.model();
        if (const auto action = selectionActionFor(*event)) {
            if (*action == SelectionAction::Clear && model->selection().items == 0) {
                event->ignore(); // Esc is free for others
                return;
            }
            endBand();
            switch (*action) {
            case SelectionAction::Toggle:
                model->toggleFocusedRow();
                break;
            case SelectionAction::All:
                model->selectAllRows();
                break;
            case SelectionAction::Invert:
                model->invertSelection();
                break;
            case SelectionAction::Clear:
                model->clearSelection();
                break;
            }
            event->accept();
            return;
        }
        if (const auto move = cursorMoveFor(*event)) {
            const QModelIndex to = this->moveCursor(*move, Qt::NoModifier);
            const bool ctrl = event->modifiers() & Qt::ControlModifier;
            const bool shift = event->modifiers() & Qt::ShiftModifier;
            if (to.isValid() && ctrl && !shift)
                this->selectionModel()->setCurrentIndex(to.siblingAtColumn(m_column),
                                                        QItemSelectionModel::NoUpdate);
            else if (to.isValid())
                model->selectRow(to.row(),
                                 shift ? (ctrl ? Mode::AddRange : Mode::Range) : Mode::Only);
            event->accept();
            return;
        }
        Base::keyPressEvent(event);
    }

    // Typing the beginning of a name goes to it, as a cursor key does.
    void keyboardSearch(const QString &text) override
    {
        const int before = this->currentIndex().row();
        Base::keyboardSearch(text);
        const int row = this->currentIndex().row();
        if (row >= 0 && row != before)
            m_list.model()->selectRow(row, Mode::Only);
    }

    core::PaneList &m_list;

private:
    static constexpr int kBandScrollMs = 30;
    static constexpr int kCopiedItems = 1000;

    static std::optional<typename Base::CursorAction> cursorMove(int key, bool sideways)
    {
        switch (key) {
        case Qt::Key_Up:
            return Base::MoveUp;
        case Qt::Key_Down:
            return Base::MoveDown;
        case Qt::Key_PageUp:
            return Base::MovePageUp;
        case Qt::Key_PageDown:
            return Base::MovePageDown;
        case Qt::Key_Home:
            return Base::MoveHome;
        case Qt::Key_End:
            return Base::MoveEnd;
        case Qt::Key_Left:
            if (sideways)
                return Base::MoveLeft;
            break;
        case Qt::Key_Right:
            if (sideways)
                return Base::MoveRight;
            break;
        default:
            break;
        }
        return std::nullopt;
    }

    std::optional<typename Base::CursorAction> cursorMoveFor(const QKeyEvent &event) const
    {
        if (event.modifiers() & ~(Qt::ShiftModifier | Qt::ControlModifier | Qt::KeypadModifier))
            return std::nullopt;
        // ← and → go between the tiles; the table scrolls sideways (Qt).
        return cursorMove(event.key(), m_viewMode == core::ViewMode::Icons);
    }

    void followFocusedRow()
    {
        const int row = m_list.model()->focusedRow();
        if (row == this->currentIndex().row())
            return;
        m_followingFocus = true;
        if (row < 0)
            this->selectionModel()->clearCurrentIndex();
        else
            this->selectionModel()->setCurrentIndex(m_list.model()->index(row, m_column),
                                                    QItemSelectionModel::NoUpdate);
        m_followingFocus = false;
    }

    void copySelection()
    {
        const core::FileListModel *model = m_list.model();
        QItemSelection copy;
        if (model->selection().items <= kCopiedItems) {
            const int lastColumn = model->columnCount() - 1;
            int left = model->selection().items;
            for (int row = 0; left > 0 && row < model->rowCount(); ++row) {
                if (!model->isRowSelected(row))
                    continue;
                const int first = row;
                while (model->isRowSelected(row + 1))
                    ++row;
                left -= row - first + 1;
                copy.append(QItemSelectionRange(model->index(first, 0), model->index(row, lastColumn)));
            }
        }
        this->selectionModel()->select(copy, QItemSelectionModel::ClearAndSelect);
    }

    QPoint scrollOffset() const { return {this->horizontalOffset(), this->verticalOffset()}; }

    void updateBand()
    {
        // As far as the viewport goes; what was passed while scrolling stays inside.
        const QRect seen = this->viewport()->rect();
        const QPoint end(std::clamp(m_bandEnd.x(), seen.left(), seen.right()),
                         std::clamp(m_bandEnd.y(), seen.top(), seen.bottom()));
        const QPoint to = end + scrollOffset();
        const QRect area(QPoint(std::min(m_bandOrigin->x(), to.x()), std::min(m_bandOrigin->y(), to.y())),
                         QPoint(std::max(m_bandOrigin->x(), to.x()), std::max(m_bandOrigin->y(), to.y())));
        // Cut a little outside the viewport: a band over 100,000 rows is too high for a widget.
        m_band->setGeometry(area.translated(-scrollOffset()).intersected(seen.adjusted(-4, -4, 4, 4)));
        withoutScrolling([&] { m_list.model()->setBandRows(rowsIn(area)); });
    }

    void scrollWithBand()
    {
        const int height = this->viewport()->height();
        const int over = m_bandEnd.y() < 0 ? m_bandEnd.y() : std::max(0, m_bandEnd.y() - height + 1);
        if (!m_band || over == 0)
            return;
        // The farther outside, the faster.
        QScrollBar *bar = this->verticalScrollBar();
        const int steps = 1 + std::abs(over) / 40;
        bar->setValue(bar->value() + (over < 0 ? -steps : steps) * bar->singleStep());
        updateBand();
    }

    void forgetPress()
    {
        m_pressed = QPersistentModelIndex();
        m_selectOnRelease.reset();
    }

    void endBand()
    {
        m_bandOrigin.reset();
        m_bandScroll.stop();
        if (!m_band)
            return;
        delete m_band;
        m_band = nullptr;
        withoutScrolling([&] { m_list.model()->endBand(); });
    }

    core::ViewMode m_viewMode;
    int m_column; // of the current index
    bool m_followingFocus = false;
    // The item the left button went down on, until it goes up or the drag starts, and what its
    // release still has to do with the selection.
    QPersistentModelIndex m_pressed;
    QPoint m_pressPosition;
    std::optional<Mode> m_selectOnRelease;
    QPersistentModelIndex m_dropRow;
    // The rubber band: where it began (contents coordinates; set by a press on an empty place),
    // where the mouse is (viewport), and what is drawn once the mouse has moved.
    std::optional<QPoint> m_bandOrigin;
    QPoint m_bandEnd;
    bool m_bandKeeps = false;
    QRubberBand *m_band = nullptr;
    QTimer m_bandScroll;
    QWidget *m_placeholder = nullptr;
    int m_placeholderHeight = 0;
    bool m_placing = false;
};

} // namespace duo::app
