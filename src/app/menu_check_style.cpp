#include "menu_check_style.h"

#include <QApplication>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QProxyStyle>
#include <QStyleOptionMenuItem>

namespace duo::app {

namespace {

class MenuCheckStyle : public QProxyStyle
{
public:
    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter,
                     const QWidget *widget) const override
    {
        const auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(option);
        if (element != CE_MenuItem || !item || item->checkType == QStyleOptionMenuItem::NotCheckable) {
            QProxyStyle::drawControl(element, option, painter, widget);
            return;
        }
        QStyleOptionMenuItem plain = *item;
        plain.checked = false;
        // The application style itself draws the item: its own copy, the base of this proxy,
        // does not follow DUO's dark theme (dark text on the dark menu).
        QApplication::style()->drawControl(element, &plain, painter, widget);
        if (!item->checked)
            return;
        // The tick in a square at the left end of the item, before the text.
        const int side = qMin(item->rect.height(), 16);
        const QRectF box(item->rect.left() + 10, item->rect.center().y() - side / 2.0 + 0.5, side,
                         side);
        QPainterPath tick;
        tick.moveTo(box.left() + side * 0.22, box.top() + side * 0.52);
        tick.lineTo(box.left() + side * 0.42, box.top() + side * 0.72);
        tick.lineTo(box.left() + side * 0.80, box.top() + side * 0.30);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QPalette::ColorGroup group =
            (item->state & State_Enabled) ? QPalette::Normal : QPalette::Disabled;
        painter->setPen(QPen(item->palette.color(group, QPalette::Text), 1.3, Qt::SolidLine,
                             Qt::RoundCap, Qt::RoundJoin));
        painter->drawPath(tick);
        painter->restore();
    }
};

} // namespace

void useOwnCheckMarks(QMenu *menu)
{
    auto *style = new MenuCheckStyle; // the application style, our check mark
    style->setParent(menu);
    menu->setStyle(style);
}

} // namespace duo::app
