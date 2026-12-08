#include "name_path_delegate.h"

#include <QApplication>
#include <QDir>
#include <QPainter>

#include <algorithm>

#include "duo/core/navigation/short_path.h"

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

QFont NamePathDelegate::pathFont(const QFont &font)
{
    QFont smaller = font;
    smaller.setBold(false);
    if (font.pointSizeF() > 0)
        smaller.setPointSizeF(std::max(6.0, font.pointSizeF() - 1.0));
    else if (font.pixelSize() > 0)
        smaller.setPixelSize(std::max(8, font.pixelSize() - 1));
    return smaller;
}

QSize NamePathDelegate::sizeHint(const QStyleOptionViewItem &option,
                                 const QModelIndex &index) const
{
    // The style's one-line row: the name line and the padding above and below it. A third of
    // that padding is taken away (task 019: the entries sit a little closer); the path line
    // goes under the name.
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    QStyleOptionViewItem item = option;
    initStyleOption(&item, index);
    const int nameHeight = QFontMetrics(item.font).height();
    const int padding = std::max(0, size.height() - nameHeight);
    size.setHeight(nameHeight + padding - padding / kPaddingCutDivisor + kLineGap
                   + QFontMetrics(pathFont(option.font)).height());
    return size;
}

void NamePathDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                             const QModelIndex &index) const
{
    QStyleOptionViewItem item = option;
    initStyleOption(&item, index);
    const QString path = index.data(m_pathRole).toString();
    const bool opened = m_openedBehind && m_openedBehind->contains(path);
    const int markRoom = opened ? kOpenedMarkRoom : 0;
    const QWidget *widget = option.widget;
    QStyle *style = widget ? widget->style() : QApplication::style();

    // The style draws the row (hover, selection) and the name in its own colours; the name is
    // cut at its end only when it is wider than the row. The name gets an empty second line,
    // so the style puts it just above the middle of the row: the path goes just below it.
    const QRect textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &item, widget);
    const QFontMetrics nameMetrics(item.font);
    const QFont smaller = pathFont(option.font);
    const QFontMetrics pathMetrics(smaller);
    item.text = nameMetrics.elidedText(item.text, Qt::ElideRight,
                                       std::max(0, textRect.width() - markRoom - 2))
                + QChar(QChar::LineSeparator) + QChar(QChar::Nbsp);
    item.displayAlignment = Qt::AlignLeft | Qt::AlignVCenter;
    style->drawControl(QStyle::CE_ItemViewItem, &item, painter, widget);

    const bool selected = option.state & QStyle::State_Selected;
    // The style indents the name by its text margin inside the text area: the path too.
    const int margin = style->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, widget) + 1;
    const int middle = textRect.top() + textRect.height() / 2;
    const QRect pathRect(textRect.left() + margin, middle + kLineGap,
                         std::max(0, textRect.width() - 2 * margin - markRoom),
                         pathMetrics.height());
    painter->save();
    painter->setFont(smaller);
    painter->setPen(option.palette.color(QPalette::PlaceholderText));
    const auto measure = [&pathMetrics](const QString &text) {
        return pathMetrics.horizontalAdvance(text);
    };
    painter->drawText(pathRect, Qt::AlignLeft | Qt::AlignVCenter,
                      core::shortPath(path, pathRect.width(), measure, QDir::separator()));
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
