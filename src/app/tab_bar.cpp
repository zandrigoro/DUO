#include "tab_bar.h"

#include "search_row.h"

#include "selection_look.h"

#include <QContextMenuEvent>
#include <QHelpEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>
#include <QWheelEvent>

#include <algorithm>
#include <utility>

namespace duo::app {

namespace {

constexpr int kTextPadding = 8;  // left of the name
constexpr int kLens = 11;        // the lens of a tab with search results, and its gap
constexpr int kLensGap = 4;
constexpr int kCloseSize = 16;   // the × button
constexpr int kCloseMargin = 4;  // right of the × button
constexpr int kGap = 1;          // between tabs
constexpr int kAccent = 2;       // the line on top of the active tab
constexpr int kFade = 40;        // width of the fade at an edge with hidden tabs
constexpr int kWheelStep = 60;   // pixels per wheel notch

} // namespace

TabBar::TabBar(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent, false);
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAccessibleName(tr("Tabs"));
}

QSize TabBar::sizeHint() const
{
    return {kMinimumTabWidth * 2, fontMetrics().height() + 10};
}

QSize TabBar::minimumSizeHint() const
{
    return {kMinimumTabWidth / 2, sizeHint().height()};
}

void TabBar::setTabs(const QList<Item> &items, int active, bool paneActive)
{
    const bool itemsChanged = items != m_items;
    const bool activeChanged = active != m_active;
    if (!itemsChanged && !activeChanged && paneActive == m_paneActive)
        return;
    m_paneActive = paneActive;
    m_active = active;
    if (itemsChanged) {
        m_items = items;
        m_hover = {};
        m_pressed = {};
        m_dropTab = -1;
        measure();
        setScrollOffset(m_scroll); // clamped to the new width
    }
    if (itemsChanged || activeChanged)
        ensureVisible(m_active);
    update();
}

void TabBar::measure()
{
    const QFontMetrics metrics = fontMetrics();
    const int room = kTextPadding + kCloseSize + kCloseMargin + 2;
    const int n = count();
    m_widths.assign(static_cast<std::size_t>(n), 0);
    m_lefts.assign(static_cast<std::size_t>(n), 0);
    m_texts.assign(static_cast<std::size_t>(n), QStaticText());
    int x = 0;
    for (int i = 0; i < n; ++i) {
        const QString &title = m_items[i].title;
        const int lens = m_items[i].search ? kLens + kLensGap : 0;
        const int width = std::clamp(metrics.horizontalAdvance(title) + room + lens, kMinimumTabWidth,
                                     kMaximumTabWidth);
        QStaticText text(metrics.elidedText(title, Qt::ElideMiddle, width - room - lens));
        text.setTextFormat(Qt::PlainText);
        text.prepare(QTransform(), font());
        const auto at = static_cast<std::size_t>(i);
        m_widths[at] = width;
        m_lefts[at] = x;
        m_texts[at] = text;
        x += width + kGap;
    }
}

int TabBar::totalWidth() const
{
    if (m_widths.empty())
        return 0;
    return m_lefts.back() + m_widths.back();
}

int TabBar::maximumScroll() const
{
    return std::max(0, totalWidth() - width());
}

void TabBar::setScrollOffset(int offset)
{
    offset = std::clamp(offset, 0, maximumScroll());
    if (offset == m_scroll)
        return;
    m_scroll = offset;
    m_hover = {};
    update();
}

void TabBar::ensureVisible(int index)
{
    if (index < 0 || index >= count())
        return;
    const auto at = static_cast<std::size_t>(index);
    const int left = m_lefts[at];
    const int right = left + m_widths[at];
    // Some room for the fade, so the tab is not under it.
    if (left - kFade < m_scroll)
        setScrollOffset(left - (index > 0 ? kFade : 0));
    else if (right + kFade > m_scroll + width())
        setScrollOffset(right - width() + (index + 1 < count() ? kFade : 0));
}

QRect TabBar::tabRect(int index) const
{
    if (index < 0 || index >= count())
        return {};
    const auto at = static_cast<std::size_t>(index);
    return {m_lefts[at] - m_scroll, 0, m_widths[at], height()};
}

QRect TabBar::closeRect(int index) const
{
    const QRect tab = tabRect(index);
    if (tab.isEmpty())
        return {};
    return {tab.right() - kCloseMargin - kCloseSize + 1, tab.center().y() - kCloseSize / 2 + 1,
            kCloseSize, kCloseSize};
}

bool TabBar::showsClose(int index) const
{
    return index == m_active || index == m_hover.index;
}

TabBar::Hit TabBar::hitAt(const QPoint &position) const
{
    for (int i = 0; i < count(); ++i) {
        if (tabRect(i).contains(position))
            return {i, closeRect(i).contains(position)};
    }
    return {};
}

void TabBar::setDropTab(int index)
{
    if (index == m_dropTab)
        return;
    m_dropTab = index;
    update();
}

void TabBar::setHover(Hit hit)
{
    if (hit == m_hover)
        return;
    m_hover = hit;
    update();
}

void TabBar::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const QPalette &colors = palette();
    const QColor rowColor = colors.color(QPalette::Window);
    painter.fillRect(rect(), rowColor);

    const int textHeight = fontMetrics().height();
    for (int i = 0; i < count(); ++i) {
        const QRect tab = tabRect(i);
        if (tab.right() < 0 || tab.left() > width())
            continue;
        const bool active = i == m_active;
        const bool hovered = i == m_hover.index;
        QColor fill = colors.color(QPalette::Button);
        if (active)
            fill = colors.color(QPalette::Base);
        else if (hovered)
            fill = colors.color(QPalette::Midlight);
        painter.fillRect(tab, fill);
        if (active) {
            const QColor accent = colors.color(m_paneActive ? QPalette::Highlight : QPalette::Mid);
            painter.fillRect(QRect(tab.left(), tab.top(), tab.width(), kAccent), accent);
        } else {
            painter.fillRect(QRect(tab.left(), tab.bottom(), tab.width(), 1),
                             colors.color(QPalette::Mid));
        }

        const QColor textColor = colors.color(active ? QPalette::Text : QPalette::ButtonText);
        int textLeft = tab.left() + kTextPadding;
        if (m_items[i].search) {
            paintLens(painter, QRectF(textLeft, tab.top() + (tab.height() - kLens) / 2.0 + (active ? 1 : 0), kLens, kLens),
                      textColor);
            textLeft += kLens + kLensGap;
        }
        painter.setPen(textColor);
        painter.drawStaticText(QPoint(textLeft,
                                      tab.top() + (tab.height() - textHeight) / 2 + (active ? 1 : 0)),
                               m_texts[static_cast<std::size_t>(i)]);
        if (showsClose(i)) {
            const QRect box = closeRect(i);
            if (m_hover.index == i && m_hover.close)
                painter.fillRect(box, colors.color(QPalette::Mid));
            painter.save();
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(colors.color(QPalette::ButtonText), 1.2));
            const QPointF c = QRectF(box).center();
            const qreal r = 3.5;
            painter.drawLine(QPointF(c.x() - r, c.y() - r), QPointF(c.x() + r, c.y() + r));
            painter.drawLine(QPointF(c.x() - r, c.y() + r), QPointF(c.x() + r, c.y() - r));
            painter.restore();
        }
    }

    if (m_dropTab >= 0 && m_dropTab < count())
        paintDropTarget(&painter, tabRect(m_dropTab).intersected(rect()), colors);

    // Fades at the edges that hide tabs.
    QColor transparent = rowColor;
    transparent.setAlpha(0);
    if (m_scroll > 0) {
        QLinearGradient fade(0, 0, kFade, 0);
        fade.setColorAt(0, rowColor);
        fade.setColorAt(1, transparent);
        painter.fillRect(QRect(0, 0, kFade, height()), fade);
    }
    if (m_scroll < maximumScroll()) {
        QLinearGradient fade(width() - kFade, 0, width(), 0);
        fade.setColorAt(0, transparent);
        fade.setColorAt(1, rowColor);
        painter.fillRect(QRect(width() - kFade, 0, kFade, height()), fade);
    }
}

void TabBar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const int before = m_scroll;
    setScrollOffset(m_scroll);
    if (before != m_scroll || event->oldSize().width() < width())
        ensureVisible(m_active);
}

void TabBar::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        measure();
        setScrollOffset(m_scroll);
        update();
    }
}

bool TabBar::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip) {
        const auto *help = static_cast<QHelpEvent *>(event);
        const Hit hit = hitAt(help->pos());
        if (hit.index < 0) {
            QToolTip::hideText();
        } else if (hit.close) {
            QToolTip::showText(help->globalPos(), tr("Close tab"), this, closeRect(hit.index));
        } else {
            QToolTip::showText(help->globalPos(), m_items[hit.index].toolTip, this,
                               tabRect(hit.index));
        }
        return true;
    }
    return QWidget::event(event);
}

void TabBar::mouseMoveEvent(QMouseEvent *event)
{
    setHover(hitAt(event->position().toPoint()));
    QWidget::mouseMoveEvent(event);
}

void TabBar::leaveEvent(QEvent *event)
{
    setHover({});
    QWidget::leaveEvent(event);
}

void TabBar::mousePressEvent(QMouseEvent *event)
{
    const Hit hit = hitAt(event->position().toPoint());
    if (event->button() == Qt::LeftButton) {
        m_pressed = hit;
        if (hit.index >= 0 && !hit.close)
            emit tabClicked(hit.index); // tabs switch on the press, as in browsers
        event->accept();
        return;
    }
    if (event->button() == Qt::MiddleButton) {
        m_pressed = hit;
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void TabBar::mouseReleaseEvent(QMouseEvent *event)
{
    const Hit hit = hitAt(event->position().toPoint());
    const Hit pressed = std::exchange(m_pressed, Hit{});
    if (event->button() == Qt::LeftButton) {
        if (pressed.close && hit == pressed)
            emit closeClicked(hit.index);
        event->accept();
        return;
    }
    if (event->button() == Qt::MiddleButton) {
        if (hit.index >= 0 && hit.index == pressed.index)
            emit middleClicked(hit.index);
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void TabBar::mouseDoubleClickEvent(QMouseEvent *event)
{
    const Hit hit = hitAt(event->position().toPoint());
    if (event->button() == Qt::LeftButton && hit.index < 0) {
        emit emptyDoubleClicked();
        event->accept();
        return;
    }
    if (event->button() == Qt::MiddleButton) {
        m_pressed = hit; // the second click of a middle double-click closes too
        event->accept();
        return;
    }
    // A double-click on a tab is two clicks on it.
    mousePressEvent(event);
}

void TabBar::wheelEvent(QWheelEvent *event)
{
    if (maximumScroll() == 0) {
        event->ignore();
        return;
    }
    const QPoint pixels = event->pixelDelta();
    const QPoint angle = event->angleDelta();
    int delta = 0;
    if (!pixels.isNull())
        delta = std::abs(pixels.x()) > std::abs(pixels.y()) ? pixels.x() : pixels.y();
    else
        delta = (std::abs(angle.x()) > std::abs(angle.y()) ? angle.x() : angle.y()) * kWheelStep / 120;
    setScrollOffset(m_scroll - delta);
    setHover(hitAt(event->position().toPoint()));
    event->accept();
}

void TabBar::contextMenuEvent(QContextMenuEvent *event)
{
    const Hit hit = hitAt(event->pos());
    emit contextMenuRequested(hit.index, event->globalPos());
    event->accept();
}

} // namespace duo::app
