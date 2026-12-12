#pragma once

#include "duo/core/list/file_list_column.h"

#include <QFrame>
#include <QList>
#include <QPointer>
#include <QString>
#include <QWidget>

namespace duo::app {

class DropArrowButton;
class FilterChips;

// One chosen filter as a chip: "Size: over 1 MB ✕".
struct FilterChip
{
    core::FileListColumn column = core::FileListColumn::Name;
    QString name;  // the column
    QString value; // the filter
    QString text() const;
    bool operator==(const FilterChip &) const = default;
};

// The list of every chip, from the ⌃⌄ "All filters" button (task 036). Each chip has its ✕.
// Closes when the last one is removed; deletes itself when closed.
class FilterChipsPopup : public QFrame
{
    Q_OBJECT

public:
    explicit FilterChipsPopup(QWidget *parent);
    void setChips(const QList<FilterChip> &chips);
    FilterChips *chips() const { return m_chips; }
    // Shows it with its top-right corner at `globalTopRight`.
    void popup(const QPoint &globalTopRight);

signals:
    void removeRequested(core::FileListColumn column);
    void chipClicked(core::FileListColumn column);

private:
    FilterChips *m_chips = nullptr;
    QPoint m_topRight;
};

// The chips of the chosen filters, after the Filters button of the search row (task 036).
// A long chip is cut with … and shows its whole text as a tooltip; ✕ removes the filter, a
// click on the chip opens its options. As with the tabs, chips that do not fit are hidden
// whole, never cut, and then the ⌃⌄ "All filters" button appears at the end of the row; it
// lists every chip. In list mode (the popup of that button) every chip is shown, one per line.
class FilterChips : public QWidget
{
    Q_OBJECT

public:
    explicit FilterChips(bool listMode = false, QWidget *parent = nullptr);

    void setChips(const QList<FilterChip> &chips);
    const QList<FilterChip> &chipList() const { return m_chips; }
    // How many chips are shown whole (the first ones).
    int shownCount() const { return m_shown; }
    DropArrowButton *allButton() const { return m_allButton; }
    FilterChipsPopup *allPopup() const { return m_popup.data(); }
    QRect chipRect(int index) const;
    QRect crossRect(int index) const;
    // The text a chip shows (cut with … when long).
    QString shownText(int index) const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void removeRequested(core::FileListColumn column);
    void chipClicked(core::FileListColumn column);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    bool event(QEvent *event) override;

private:
    int chipWidth(int index) const;
    int chipHeight() const;
    void layoutChips();
    void showAllPopup();

    bool m_listMode = false;
    QList<FilterChip> m_chips;
    QList<QRect> m_rects; // of the shown chips
    int m_shown = 0;
    DropArrowButton *m_allButton = nullptr;
    QPointer<FilterChipsPopup> m_popup;
};

} // namespace duo::app
