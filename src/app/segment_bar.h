#pragma once

#include <QList>
#include <QStaticText>
#include <QString>
#include <QWidget>

#include <vector>

namespace duo::app {

// The address shown as segments (the "segments" look of the address field): each segment's
// name as a flat button, after each one a small drawn arrow › that opens the segment's
// drop-down (drawn ⌄ while it is open). When the path is too long, the first segments are
// hidden behind a « button at the left; the current folder and its parent are always shown,
// and a name is elided only when it alone does not fit.
// Painted in one widget (no child widgets): only the shown names are measured on a resize.
// It only shows the names it is given and reports clicks (left and middle button, with the
// keyboard modifiers; the pane decides what they do).
class SegmentBar : public QWidget
{
    Q_OBJECT

public:
    explicit SegmentBar(QWidget *parent = nullptr);

    // The shown names, from the root to the current folder.
    void setNames(const QStringList &names);
    int count() const { return static_cast<int>(m_names.size()); }

    // The segment whose arrow is drawn open (⌄); -1 = none.
    void setOpenArrow(int index);
    int openArrow() const { return m_openArrow; }

    // Segments hidden behind «, counted from the root (0 = « not shown).
    int hiddenCount() const { return m_first; }
    // In this widget's coordinates; empty when not shown.
    QRect nameRect(int index) const;
    QRect arrowRect(int index) const;
    QRect overflowRect() const { return m_overflowRect; }
    // The shown segment whose name or arrow is at `position`, or -1.
    int segmentAt(const QPoint &position) const;
    // The segment files dragged over the bar would be dropped into, highlighted; -1: none (task 032).
    void setDropSegment(int index);
    int dropSegment() const { return m_dropSegment; }

signals:
    // A click on a name with the left or the middle button. Sent for the last segment (the
    // current folder) too: a plain click there does nothing, Ctrl+click opens a new tab.
    // A double-click with the middle button or Ctrl is one click, not two.
    void segmentClicked(int index, Qt::MouseButton button, Qt::KeyboardModifiers modifiers);
    // A press on the arrow after segment `index`.
    void arrowPressed(int index);
    // A press on «.
    void overflowPressed();
    // A press on the empty part right of the segments.
    void emptyPressed();
    // hiddenCount() changed (new names or a new width).
    void hiddenCountChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    enum class Part {
        None,
        Name,
        Arrow,
        Overflow,
    };
    struct Hit
    {
        Part part = Part::None;
        int index = -1;
        bool operator==(const Hit &) const = default;
    };

    void measure();
    void relayout();
    void layoutSegments();
    Hit hitAt(const QPoint &position) const;
    void setHover(Hit hit);

    QStringList m_names;
    std::vector<int> m_textWidths; // natural width of each name
    // The layout: the first shown segment, the rectangles and (elided) texts of each.
    int m_first = 0;
    QRect m_overflowRect;
    std::vector<QRect> m_nameRects;
    std::vector<QRect> m_arrowRects;
    // The shown (maybe elided) names, laid out once and kept while they do not change: a
    // resize repaints the bar in every frame.
    std::vector<QStaticText> m_shownTexts;
    int m_openArrow = -1;
    Hit m_hover;
    Hit m_pressed;
    Qt::MouseButton m_pressedButton = Qt::NoButton;
    int m_dropSegment = -1;
};

} // namespace duo::app
