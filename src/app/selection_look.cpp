#include "selection_look.h"

#include <QPainter>
#include <QPalette>

namespace duo::app {

namespace {

constexpr qreal kRadius = 4; // as the windows11 style rounds a selected row

} // namespace

void paintSelectedBack(QPainter *painter, const QRect &rect, const QPalette &palette)
{
    const bool dark = palette.color(QPalette::Base).lightness() < 128;
    QColor tint = palette.color(QPalette::Highlight);
    tint.setAlphaF(dark ? 0.35f : 0.2f);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(tint);
    painter->drawRoundedRect(rect, kRadius, kRadius);
    painter->restore();
}

void paintFocusFrame(QPainter *painter, const QRect &rect, const QPalette &palette)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(palette.color(QPalette::Text), 1));
    painter->setBrush(Qt::NoBrush);
    painter->drawRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), kRadius, kRadius);
    painter->restore();
}

void paintDropTarget(QPainter *painter, const QRect &rect, const QPalette &palette)
{
    const QColor accent = palette.color(QPalette::Highlight);
    QColor tint = accent;
    tint.setAlphaF(0.25f);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(accent, 2));
    painter->setBrush(tint);
    painter->drawRoundedRect(QRectF(rect).adjusted(1, 1, -1, -1), kRadius, kRadius);
    painter->restore();
}

} // namespace duo::app
