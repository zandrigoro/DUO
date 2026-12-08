#include "drop_arrow_button.h"

#include <QPainter>
#include <QPen>
#include <QPolygonF>

namespace duo::app {

namespace {

constexpr int kGlyph = 12; // logical pixels, as the refresh button

} // namespace

DropArrowButton::DropArrowButton(Sign sign, QWidget *parent)
    : QToolButton(parent)
    , m_sign(sign)
{
    setAutoRaise(true);
    setFocusPolicy(Qt::NoFocus);
}

QSize DropArrowButton::sizeHint() const
{
    return {kGlyph + 12, kGlyph + 6};
}

void DropArrowButton::paintEvent(QPaintEvent *event)
{
    QToolButton::paintEvent(event); // the hover and pressed panel; no text, no icon
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor color = palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled,
                                         QPalette::WindowText);
    const QPointF c(width() / 2.0, height() / 2.0);

    if (m_sign == Sign::Arrow) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        const qreal w = kGlyph / 2.0;
        const qreal h = kGlyph / 3.0;
        const QPointF a(c.x(), c.y() + 1);
        painter.drawPolygon(QPolygonF{QPointF(a.x() - w / 2, a.y() - h / 2),
                                      QPointF(a.x() + w / 2, a.y() - h / 2),
                                      QPointF(a.x(), a.y() + h / 2)});
        return;
    }

    // Lines of the same weight as the other painted signs; round ends look the same at
    // 100, 150 and 200 % scale.
    QPen pen(color, 1.3);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    if (m_sign == Sign::Clock) {
        const qreal r = kGlyph / 2.0 - 0.75; // the circle fits the 12 px square with its pen
        painter.drawEllipse(c, r, r);
        painter.drawLine(c, QPointF(c.x(), c.y() - r * 0.6));       // to 12 o'clock
        painter.drawLine(c, QPointF(c.x() + r * 0.45, c.y() + r * 0.25)); // towards 4
        return;
    }

    // UpDown: ⌃ over ⌄.
    const qreal half = 3.0;  // half the width of a chevron
    const qreal h = 2.5;     // its height
    const qreal gap = 2.0;   // half the space between them
    painter.drawPolyline(QPolygonF{QPointF(c.x() - half, c.y() - gap),
                                   QPointF(c.x(), c.y() - gap - h),
                                   QPointF(c.x() + half, c.y() - gap)});
    painter.drawPolyline(QPolygonF{QPointF(c.x() - half, c.y() + gap),
                                   QPointF(c.x(), c.y() + gap + h),
                                   QPointF(c.x() + half, c.y() + gap)});
}

} // namespace duo::app
