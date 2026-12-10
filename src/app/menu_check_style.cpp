#include "menu_check_style.h"

#include <QApplication>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QProxyStyle>
#include <QStyleOptionMenuItem>

namespace duo::app {

namespace {

class MenuMarkStyle : public QProxyStyle
{
public:
    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter,
                     const QWidget *widget) const override
    {
        const auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(option);
        if (element != CE_MenuItem || !item) {
            QProxyStyle::drawControl(element, option, painter, widget);
            return;
        }
        // The application style itself draws every item: its own copy, the base of this proxy,
        // does not follow DUO's dark theme (dark text on the dark menu).
        QStyleOptionMenuItem plain = *item;
        plain.checked = false;
        QApplication::style()->drawControl(element, &plain, painter, widget);
        if (item->menuItemType == QStyleOptionMenuItem::SubMenu
            && QApplication::style()->name() == QLatin1String("windows11"))
            drawArrow(*item, painter);
        if (item->checkType == QStyleOptionMenuItem::NotCheckable || !item->checked)
            return;
        // The tick in a square at the left end of the item, before the text.
        const int side = qMin(item->rect.height(), 16);
        const QRectF box(item->rect.left() + 10, item->rect.center().y() - side / 2.0 + 0.5, side,
                         side);
        QPainterPath tick;
        tick.moveTo(box.left() + side * 0.22, box.top() + side * 0.52);
        tick.lineTo(box.left() + side * 0.42, box.top() + side * 0.72);
        tick.lineTo(box.left() + side * 0.80, box.top() + side * 0.30);
        drawMark(*item, tick, painter);
    }

private:
    // "›" at the right end of the item.
    static void drawArrow(const QStyleOptionMenuItem &item, QPainter *painter)
    {
        const QPointF tip(item.rect.right() - 11.5, item.rect.center().y() + 0.5);
        QPainterPath arrow;
        arrow.moveTo(tip + QPointF(-3.5, -3.5));
        arrow.lineTo(tip);
        arrow.lineTo(tip + QPointF(-3.5, 3.5));
        drawMark(item, arrow, painter);
    }

    static void drawMark(const QStyleOptionMenuItem &item, const QPainterPath &mark, QPainter *painter)
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QPalette::ColorGroup group =
            (item.state & State_Enabled) ? QPalette::Normal : QPalette::Disabled;
        painter->setPen(QPen(item.palette.color(group, QPalette::Text), 1.3, Qt::SolidLine,
                             Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(mark);
        painter->restore();
    }
};

} // namespace

void useOwnMenuMarks(QMenu *menu)
{
    auto *style = new MenuMarkStyle; // the application style, our marks
    style->setParent(menu);
    menu->setStyle(style);
}

} // namespace duo::app
