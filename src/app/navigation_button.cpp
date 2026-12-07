#include "navigation_button.h"

#include <QPainter>
#include <QPainterPath>

namespace duo::app {

namespace {

constexpr int kGlyph = 12; // logical pixels

} // namespace

NavigationButton::NavigationButton(Arrow arrow, QWidget *parent)
    : QToolButton(parent)
    , m_arrow(arrow)
{
    setAutoRaise(true);
    setFocusPolicy(Qt::TabFocus);
}

QSize NavigationButton::sizeHint() const
{
    return {kGlyph + 12, kGlyph + 8};
}

void NavigationButton::paintEvent(QPaintEvent *event)
{
    QToolButton::paintEvent(event); // the hover and pressed panel
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor color = palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled,
                                         QPalette::ButtonText);
    painter.setPen(QPen(color, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.translate(width() / 2.0, height() / 2.0);
    if (m_arrow == Arrow::Right)
        painter.rotate(180);
    else if (m_arrow == Arrow::Up)
        painter.rotate(90);
    // An arrow pointing left: a shaft and a head.
    const qreal half = kGlyph / 2.0 - 0.5;
    QPainterPath arrow;
    arrow.moveTo(half, 0);
    arrow.lineTo(-half, 0);
    arrow.moveTo(-half + 4.5, -4.5);
    arrow.lineTo(-half, 0);
    arrow.lineTo(-half + 4.5, 4.5);
    painter.drawPath(arrow);
}

} // namespace duo::app
