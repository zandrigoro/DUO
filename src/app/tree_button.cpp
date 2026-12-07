#include "tree_button.h"

#include <QPainter>

namespace duo::app {

namespace {

constexpr int kGlyph = 12; // logical pixels

} // namespace

TreeButton::TreeButton(QWidget *parent)
    : QToolButton(parent)
{
    setAutoRaise(true);
    setCheckable(true);
    setFocusPolicy(Qt::TabFocus);
    setTreeShown(false);
}

void TreeButton::setTreeShown(bool shown)
{
    setChecked(shown);
    const QString text = shown ? tr("Hide folder tree") : tr("Show folder tree");
    setToolTip(text);
    setAccessibleName(text);
}

QSize TreeButton::sizeHint() const
{
    return {kGlyph + 12, kGlyph + 8};
}

void TreeButton::paintEvent(QPaintEvent *event)
{
    QToolButton::paintEvent(event); // the hover, pressed and checked panel
    QPainter painter(this);
    const QColor color = palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled,
                                         QPalette::ButtonText);
    const qreal left = (width() - kGlyph) / 2.0;
    const qreal top = (height() - kGlyph) / 2.0;
    // A parent row and two child rows, joined by a branch line.
    painter.fillRect(QRectF(left, top, 3, 3), color);
    painter.fillRect(QRectF(left + 4, top + 0.5, kGlyph - 4, 2), color);
    painter.fillRect(QRectF(left + 1, top + 3, 1, 7.5), color);
    for (int row = 0; row < 2; ++row) {
        const qreal y = top + 5 + row * 4.5;
        painter.fillRect(QRectF(left + 1, y + 0.5, 3, 1), color);
        painter.fillRect(QRectF(left + 5, y, 2, 2), color);
        painter.fillRect(QRectF(left + 8, y, kGlyph - 8, 2), color);
    }
}

} // namespace duo::app
