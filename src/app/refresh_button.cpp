#include "refresh_button.h"

#include <QPainter>
#include <QPainterPath>
#include <QtMath>

#include <cmath>

namespace duo::app {

namespace {

constexpr int kGlyph = 12; // logical pixels, as the view mode button

} // namespace

RefreshButton::RefreshButton(QWidget *parent)
    : QToolButton(parent)
{
    setAutoRaise(true);
    setFocusPolicy(Qt::TabFocus); // a click leaves the keyboard focus in the list
    setStopShown(false, {});
}

void RefreshButton::setStopShown(bool stop, const QString &shortcut, bool withText)
{
    const bool wider = (stop && withText) != (m_stop && m_withText);
    m_stop = stop;
    m_withText = withText;
    const QString text = stop ? tr("Stop") : tr("Refresh (%1)").arg(shortcut);
    setToolTip(text);
    setAccessibleName(text);
    if (wider)
        updateGeometry();
    update();
}

QSize RefreshButton::sizeHint() const
{
    if (showsStopText())
        return {kGlyph + 16 + fontMetrics().horizontalAdvance(tr("Stop")), kGlyph + 6};
    return {kGlyph + 12, kGlyph + 6};
}

void RefreshButton::paintEvent(QPaintEvent *event)
{
    QToolButton::paintEvent(event); // the hover and pressed panel; no text, no icon
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor color = palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled,
                                         QPalette::WindowText);
    const QRectF box(QPointF((width() - kGlyph) / 2.0, (height() - kGlyph) / 2.0),
                     QSizeF(kGlyph, kGlyph));
    if (m_stop) {
        // A filled square, a little smaller than the glyph box; then the word.
        if (m_withText) {
            const QRectF square(6, box.top(), kGlyph, kGlyph);
            painter.fillRect(square.adjusted(2, 2, -2, -2), color);
            painter.setPen(color);
            painter.drawText(QRectF(square.right() + 2, 0, width() - square.right() - 2, height()),
                             Qt::AlignLeft | Qt::AlignVCenter, tr("Stop"));
            return;
        }
        painter.fillRect(box.adjusted(2, 2, -2, -2), color);
        return;
    }
    // An open circle (from about one o'clock round to eleven) with an arrowhead at its end.
    const qreal pen = 1.5;
    const QRectF circle = box.adjusted(pen, pen, -pen, -pen);
    painter.setPen(QPen(color, pen, Qt::SolidLine, Qt::FlatCap));
    painter.setBrush(Qt::NoBrush);
    constexpr int kStart = 60;  // degrees, counter-clockwise from three o'clock
    constexpr int kSpan = 300;
    painter.drawArc(circle, kStart * 16, -kSpan * 16);
    // The arrowhead at the start of the arc, pointing along it (clockwise).
    const QPointF centre = circle.center();
    const qreal radius = circle.width() / 2.0;
    const qreal angle = qDegreesToRadians(static_cast<qreal>(kStart));
    const QPointF tip(centre.x() + radius * std::cos(angle), centre.y() - radius * std::sin(angle));
    const qreal size = 3.5;
    QPainterPath head;
    head.moveTo(tip + QPointF(size, -size * 0.2));
    head.lineTo(tip + QPointF(-size * 0.9, -size * 0.9));
    head.lineTo(tip + QPointF(-size * 0.2, size * 1.1));
    head.closeSubpath();
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawPath(head);
}

} // namespace duo::app
