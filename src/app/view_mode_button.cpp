#include "view_mode_button.h"

#include <QPainter>

namespace duo::app {

namespace {

constexpr int kGlyph = 12; // logical pixels

} // namespace

ViewModeButton::ViewModeButton(QWidget *parent)
    : QToolButton(parent)
{
    setAutoRaise(true);
    setFocusPolicy(Qt::TabFocus); // a click leaves the keyboard focus in the list
    setTarget(core::ViewMode::Icons);
}

void ViewModeButton::setTarget(core::ViewMode target)
{
    m_target = target;
    const QString text = target == core::ViewMode::Icons ? tr("Show as icons")
                                                         : tr("Show as table");
    setToolTip(text);
    setAccessibleName(text);
    update();
}

QSize ViewModeButton::sizeHint() const
{
    return {kGlyph + 12, kGlyph + 6};
}

void ViewModeButton::paintEvent(QPaintEvent *event)
{
    QToolButton::paintEvent(event); // the hover and pressed panel; no text, no icon
    QPainter painter(this);
    const QColor color = palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled,
                                         QPalette::WindowText);
    const QRectF box(QPointF((width() - kGlyph) / 2.0, (height() - kGlyph) / 2.0),
                     QSizeF(kGlyph, kGlyph));
    if (m_target == core::ViewMode::Icons) {
        // Four tiles in a 2 x 2 grid.
        const qreal cell = (kGlyph - 2) / 2.0;
        for (int row = 0; row < 2; ++row) {
            for (int column = 0; column < 2; ++column) {
                painter.fillRect(QRectF(box.left() + column * (cell + 2),
                                        box.top() + row * (cell + 2), cell, cell),
                                 color);
            }
        }
    } else {
        // Three rows of a table: a small mark and a line each.
        for (int row = 0; row < 3; ++row) {
            const qreal top = box.top() + 1 + row * 4;
            painter.fillRect(QRectF(box.left(), top, 2, 2), color);
            painter.fillRect(QRectF(box.left() + 4, top, kGlyph - 4, 2), color);
        }
    }
}

} // namespace duo::app
