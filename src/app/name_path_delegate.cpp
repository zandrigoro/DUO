#include "name_path_delegate.h"

#include <QApplication>
#include <QPainter>

#include <algorithm>

namespace duo::app {

NamePathDelegate::NamePathDelegate(int pathRole, int boldRole,
                                   const QSet<QString> *openedBehind, QObject *parent)
    : QStyledItemDelegate(parent)
    , m_pathRole(pathRole)
    , m_boldRole(boldRole)
    , m_openedBehind(openedBehind)
{
}

void NamePathDelegate::initStyleOption(QStyleOptionViewItem *option,
                                       const QModelIndex &index) const
{
    QStyledItemDelegate::initStyleOption(option, index);
    if (m_boldRole != 0 && index.data(m_boldRole).toBool())
        option->font.setBold(true);
}

void NamePathDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                             const QModelIndex &index) const
{
    QStyleOptionViewItem item = option;
    initStyleOption(&item, index);
    const QString path = index.data(m_pathRole).toString();
    const bool opened = m_openedBehind && m_openedBehind->contains(path);
    const int markRoom = opened ? kOpenedMarkRoom : 0;
    const QFontMetrics nameMetrics(item.font);
    const int nameWidth = std::min(nameMetrics.horizontalAdvance(item.text) + 2,
                                   option.rect.width() / 2);
    const QString name = item.text;
    // The style draws the row (hover, selection) and the name in its own colours.
    item.text = nameMetrics.elidedText(name, Qt::ElideMiddle, nameWidth);
    const QWidget *widget = option.widget;
    QStyle *style = widget ? widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &item, painter, widget);

    const bool selected = option.state & QStyle::State_Selected;
    const QRect textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &item, widget);
    const QRect pathRect(textRect.left() + nameWidth + kPathGap, textRect.top(),
                         std::max(0, textRect.right() - textRect.left() - nameWidth - kPathGap
                                         - markRoom),
                         textRect.height());
    painter->save();
    painter->setFont(option.font);
    painter->setPen(option.palette.color(QPalette::PlaceholderText));
    painter->drawText(pathRect, Qt::AlignLeft | Qt::AlignVCenter,
                      option.fontMetrics.elidedText(path, Qt::ElideMiddle, pathRect.width()));
    if (opened) {
        QColor color = option.palette.color(selected ? QPalette::HighlightedText
                                                     : QPalette::PlaceholderText);
        if (selected)
            color.setAlphaF(0.7f);
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(Qt::NoPen);
        painter->setBrush(color);
        const qreal radius = 2.5;
        painter->drawEllipse(QPointF(option.rect.right() - kOpenedMarkRoom / 2.0 + 1,
                                     QRectF(option.rect).center().y()),
                             radius, radius);
    }
    painter->restore();
}

} // namespace duo::app
