#pragma once

#include <QList>
#include <QStaticText>
#include <QString>
#include <QWidget>

#include <vector>

namespace duo::app {

// The tab row of a pane (row 2): one row of tabs, each with its folder name, a × on hover and
// on the active tab, and its full path as the tooltip. A tab fits its name between about
// kMinimumTabWidth and kMaximumTabWidth logical pixels (the name is elided in the middle
// beyond). Tabs never get narrower than the minimum: when they do not fit, the row scrolls
// with the mouse wheel and a fade at an edge shows that tabs are hidden there. The active tab
// is kept in view when it changes.
// Painted in one widget (no child widgets). It only shows what it is given and reports what
// the user did; the pane passes that on to Core.
class TabBar : public QWidget
{
    Q_OBJECT

public:
    static constexpr int kMinimumTabWidth = 100;
    static constexpr int kMaximumTabWidth = 220;

    struct Item
    {
        QString title;
        QString toolTip;
        bool search = false; // shows search results: a lens before the title (task 035)
        bool operator==(const Item &) const = default;
    };

    explicit TabBar(QWidget *parent = nullptr);

    // The tabs to show and which is active (-1 = none). `paneActive`: the pane is the active
    // pane (the accent of the active tab is drawn in the highlight colour, else a quiet one).
    void setTabs(const QList<Item> &items, int active, bool paneActive);
    int count() const { return static_cast<int>(m_items.size()); }
    int activeIndex() const { return m_active; }

    // The tab rectangle in this widget's coordinates (scroll applied); empty when out of range.
    QRect tabRect(int index) const;
    QRect closeRect(int index) const;
    // How far the row is scrolled (logical pixels) and how far it can be.
    int scrollOffset() const { return m_scroll; }
    int maximumScroll() const;
    void setScrollOffset(int offset);
    // Scrolls so that tab `index` is fully shown.
    void ensureVisible(int index);
    // The tab at `position` (this widget's coordinates), or -1.
    int tabAt(const QPoint &position) const { return hitAt(position).index; }
    // The tab files dragged over the row would be dropped into, highlighted; -1: none (task 032).
    void setDropTab(int index);
    int dropTab() const { return m_dropTab; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void tabClicked(int index);
    void closeClicked(int index);
    void middleClicked(int index);
    // A double-click on the empty part of the row.
    void emptyDoubleClicked();
    void contextMenuRequested(int index, const QPoint &globalPosition);

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    struct Hit
    {
        int index = -1;
        bool close = false;
        bool operator==(const Hit &) const = default;
    };

    void measure();
    int totalWidth() const;
    Hit hitAt(const QPoint &position) const;
    void setHover(Hit hit);
    bool showsClose(int index) const;

    QList<Item> m_items;
    std::vector<int> m_widths;     // of each tab
    std::vector<int> m_lefts;      // left edge of each tab, unscrolled
    std::vector<QStaticText> m_texts; // the (elided) names, laid out once
    int m_active = -1;
    bool m_paneActive = false;
    int m_scroll = 0;
    Hit m_hover;
    Hit m_pressed;
    int m_dropTab = -1;
};

} // namespace duo::app
