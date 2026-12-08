#include "drop_arrow_button.h"

#include <QPainter>
#include <QPolygonF>

namespace duo::app {

namespace {

constexpr int kGlyph = 12; // logical pixels, as the refresh button

} // namespace

DropArrowButton::DropArrowButton(QWidget *parent)
    : QToolButton(parent)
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
    painter.setPen(Qt::NoPen);
    painter.setBrush(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled,
                                     QPalette::WindowText));
    const QPointF c(width() / 2.0, height() / 2.0 + 1);
    const qreal w = kGlyph / 2.0;
    const qreal h = kGlyph / 3.0;
    painter.drawPolygon(QPolygonF{QPointF(c.x() - w / 2, c.y() - h / 2),
                                  QPointF(c.x() + w / 2, c.y() - h / 2),
                                  QPointF(c.x(), c.y() + h / 2)});
}

} // namespace duo::app
