#include "segment_bar.h"

#include "selection_look.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace duo::app {

namespace {

constexpr int kNamePadding = 5;   // left and right of a name, logical pixels
constexpr int kArrowWidth = 14;
constexpr int kOverflowWidth = 20;
constexpr int kMinimumName = 24;  // an elided name is never narrower
constexpr qreal kChevron = 3.5;   // half the height of the drawn › arrow

// A chevron centred at `center`: › (pointing right) or ⌄ (pointing down); « is two of them
// pointing left.
void drawChevron(QPainter &painter, QPointF center, qreal angle)
{
    painter.save();
    painter.translate(center);
    painter.rotate(angle);
    QPainterPath path;
    path.moveTo(-kChevron / 2, -kChevron);
    path.lineTo(kChevron / 2, 0);
    path.lineTo(-kChevron / 2, kChevron);
    painter.drawPath(path);
    painter.restore();
}

} // namespace

SegmentBar::SegmentBar(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);
    setCursor(Qt::ArrowCursor);
}

void SegmentBar::setNames(const QStringList &names)
{
    if (names == m_names)
        return;
    m_names = names;
    m_shownTexts.clear();
    m_openArrow = -1;
    m_hover = {};
    m_pressed = {};
    measure();
    relayout();
    update();
}

void SegmentBar::setOpenArrow(int index)
{
    if (index == m_openArrow)
        return;
    m_openArrow = index;
    update();
}

QRect SegmentBar::nameRect(int index) const
{
    if (index < m_first || index >= count())
        return {};
    return m_nameRects[static_cast<std::size_t>(index)];
}

QRect SegmentBar::arrowRect(int index) const
{
    if (index < m_first || index >= count())
        return {};
    return m_arrowRects[static_cast<std::size_t>(index)];
}

void SegmentBar::measure()
{
    const QFontMetrics metrics = fontMetrics();
    m_textWidths.clear();
    for (const QString &name : m_names)
        m_textWidths.push_back(metrics.horizontalAdvance(name));
}

void SegmentBar::relayout()
{
    const int hiddenBefore = m_first;
    layoutSegments();
    if (m_first != hiddenBefore)
        emit hiddenCountChanged();
}

void SegmentBar::layoutSegments()
{
    const int n = count();
    m_nameRects.assign(static_cast<std::size_t>(n), QRect());
    m_arrowRects.assign(static_cast<std::size_t>(n), QRect());
    m_shownTexts.resize(static_cast<std::size_t>(n));
    m_overflowRect = {};
    m_first = 0;
    if (n == 0)
        return;

    const int available = width();
    std::vector<int> widths(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        widths[static_cast<std::size_t>(i)] = m_textWidths[static_cast<std::size_t>(i)] + 2 * kNamePadding;

    // The first segment to show: as many as fit; the current folder and its parent always.
    const int lastFirst = std::max(0, n - 2);
    int total = 0;
    for (int i = 0; i < n; ++i)
        total += widths[static_cast<std::size_t>(i)] + kArrowWidth;
    int first = 0;
    while (first < lastFirst && total > available) {
        if (first == 0)
            total += kOverflowWidth;
        total -= widths[static_cast<std::size_t>(first)] + kArrowWidth;
        ++first;
    }
    m_first = first;

    // Still too wide (only the last two, or one, are left): elide, the parent first down to
    // half of the room, then the current folder.
    if (total > available) {
        const int room = available - (first > 0 ? kOverflowWidth : 0) - (n - first) * kArrowWidth;
        int &current = widths[static_cast<std::size_t>(n - 1)];
        if (n - first == 2) {
            int &parent = widths[static_cast<std::size_t>(n - 2)];
            parent = std::max(kMinimumName, std::min(parent, std::max(room - current, room / 2)));
            current = std::max(kMinimumName, std::min(current, room - parent));
        } else {
            current = std::max(kMinimumName, std::min(current, room));
        }
    }

    const QFontMetrics metrics = fontMetrics();
    int x = 0;
    const int h = height();
    if (first > 0) {
        m_overflowRect = QRect(x, 0, kOverflowWidth, h);
        x += kOverflowWidth;
    }
    for (int i = first; i < n; ++i) {
        const auto s = static_cast<std::size_t>(i);
        m_nameRects[s] = QRect(x, 0, widths[s], h);
        x += widths[s];
        m_arrowRects[s] = QRect(x, 0, kArrowWidth, h);
        x += kArrowWidth;
        const int textWidth = widths[s] - 2 * kNamePadding;
        const QString shown = textWidth >= m_textWidths[s]
                                  ? m_names[i]
                                  : metrics.elidedText(m_names[i], Qt::ElideRight, textWidth);
        if (m_shownTexts[s].text() != shown) {
            m_shownTexts[s].setText(shown);
            m_shownTexts[s].setTextFormat(Qt::PlainText);
            m_shownTexts[s].setPerformanceHint(QStaticText::AggressiveCaching);
        }
    }
}

SegmentBar::Hit SegmentBar::hitAt(const QPoint &position) const
{
    if (m_overflowRect.contains(position))
        return {Part::Overflow, -1};
    for (int i = m_first; i < count(); ++i) {
        const auto s = static_cast<std::size_t>(i);
        if (m_nameRects[s].contains(position))
            return {Part::Name, i};
        if (m_arrowRects[s].contains(position))
            return {Part::Arrow, i};
    }
    return {};
}

int SegmentBar::segmentAt(const QPoint &position) const
{
    const Hit hit = hitAt(position);
    return hit.part == Part::Name || hit.part == Part::Arrow ? hit.index : -1;
}

void SegmentBar::setDropSegment(int index)
{
    if (index == m_dropSegment)
        return;
    m_dropSegment = index;
    update();
}

void SegmentBar::setHover(Hit hit)
{
    // The current folder's name is not a button: no hover.
    if (hit.part == Part::Name && hit.index == count() - 1)
        hit = {};
    if (hit == m_hover)
        return;
    m_hover = hit;
    update();
}

void SegmentBar::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const QPalette &pal = palette();
    const auto panel = [&](const QRect &rect, const Hit &hit) {
        const bool pressed = m_pressed == hit && m_hover == hit;
        const bool hovered = m_hover == hit
                             || (hit.part == Part::Arrow && hit.index == m_openArrow);
        if (!pressed && !hovered)
            return;
        QColor fill = pal.color(QPalette::Highlight);
        fill.setAlpha(pressed ? 70 : 35);
        painter.fillRect(rect.adjusted(0, 1, 0, -1), fill);
    };

    const QColor text = pal.color(QPalette::Text);
    const int textTop = (height() - fontMetrics().height()) / 2;
    painter.setPen(QPen(text, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    if (!m_overflowRect.isEmpty()) {
        panel(m_overflowRect, {Part::Overflow, -1});
        const QPointF c = QRectF(m_overflowRect).center();
        painter.setRenderHint(QPainter::Antialiasing, true);
        drawChevron(painter, c - QPointF(2, 0), 180);
        drawChevron(painter, c + QPointF(2, 0), 180);
        painter.setRenderHint(QPainter::Antialiasing, false);
    }
    for (int i = m_first; i < count(); ++i) {
        const auto s = static_cast<std::size_t>(i);
        panel(m_nameRects[s], {Part::Name, i});
        panel(m_arrowRects[s], {Part::Arrow, i});
        painter.setPen(text);
        painter.drawStaticText(QPoint(m_nameRects[s].left() + kNamePadding, textTop),
                               m_shownTexts[s]);
        QColor arrow = text;
        if (i != m_openArrow)
            arrow.setAlphaF(0.6f);
        painter.setPen(QPen(arrow, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setRenderHint(QPainter::Antialiasing, true);
        drawChevron(painter, QRectF(m_arrowRects[s]).center(), i == m_openArrow ? 90 : 0);
        painter.setRenderHint(QPainter::Antialiasing, false);
    }
    if (m_dropSegment >= m_first && m_dropSegment < count()) {
        const auto s = static_cast<std::size_t>(m_dropSegment);
        paintDropTarget(&painter, m_nameRects[s].united(m_arrowRects[s]), pal);
    }
}

void SegmentBar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    relayout();
}

void SegmentBar::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        measure();
        relayout();
        update();
    }
}

void SegmentBar::mouseMoveEvent(QMouseEvent *event)
{
    setHover(hitAt(event->position().toPoint()));
    QWidget::mouseMoveEvent(event);
}

void SegmentBar::leaveEvent(QEvent *event)
{
    setHover({});
    QWidget::leaveEvent(event);
}

void SegmentBar::mousePressEvent(QMouseEvent *event)
{
    const Hit hit = hitAt(event->position().toPoint());
    if (event->button() == Qt::MiddleButton && hit.part == Part::Name) {
        event->accept();
        m_pressed = hit;
        m_pressedButton = Qt::MiddleButton;
        return;
    }
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    event->accept();
    switch (hit.part) {
    case Part::None:
        emit emptyPressed();
        return;
    case Part::Arrow:
        emit arrowPressed(hit.index); // menus open on the press
        return;
    case Part::Overflow:
        emit overflowPressed();
        return;
    case Part::Name:
        m_pressed = hit;
        m_pressedButton = Qt::LeftButton;
        setHover(hit);
        update();
        return;
    }
}

void SegmentBar::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton && event->button() != Qt::MiddleButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    const Hit pressed = m_pressed;
    const Qt::MouseButton button = m_pressedButton;
    if (button != event->button()) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    m_pressed = {};
    m_pressedButton = Qt::NoButton;
    update();
    event->accept();
    if (pressed.part == Part::Name && hitAt(event->position().toPoint()) == pressed)
        emit segmentClicked(pressed.index, button, event->modifiers());
}

void SegmentBar::mouseDoubleClickEvent(QMouseEvent *event)
{
    // The second press of a double-click is a press again (a second click), except with the
    // middle button or Ctrl: one new tab, not two.
    if (event->button() == Qt::MiddleButton || (event->modifiers() & Qt::ControlModifier)) {
        event->accept();
        return;
    }
    mousePressEvent(event);
}

} // namespace duo::app
