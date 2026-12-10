#include "drop_hint.h"

#include <QPainter>

#include <algorithm>

#include "file_action_texts.h"

namespace duo::app {

namespace {

constexpr int kMargin = 6;
constexpr int kSign = 12;
constexpr int kMostText = 320; // a longer name loses its middle
constexpr QPoint kFromMouse(18, 22); // under the arrow of the mouse

} // namespace

DropHint::DropHint(QWidget *window)
    : QWidget(window)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    hide();
}

void DropHint::showAt(const QPoint &mouse, core::DropEffect effect, const QString &folder)
{
    const QFontMetrics metrics = fontMetrics();
    QString text = FileActionTexts::dropHint(effect, folder);
    if (const int over = metrics.horizontalAdvance(text) - kMostText; over > 0) {
        const int name = std::max(metrics.averageCharWidth() * 8, metrics.horizontalAdvance(folder) - over);
        text = FileActionTexts::dropHint(effect, metrics.elidedText(folder, Qt::ElideMiddle, name));
    }
    if (text != m_text || effect != m_effect) {
        m_text = text;
        m_effect = effect;
        resize(kMargin + kSign + kMargin + metrics.horizontalAdvance(text) + kMargin + 2,
               metrics.height() + kMargin + 2);
        update();
    }
    QPoint place = mouse + kFromMouse;
    place.setX(std::clamp(place.x(), 0, std::max(0, parentWidget()->width() - width())));
    if (place.y() + height() > parentWidget()->height())
        place.setY(mouse.y() - height() - 4); // over the mouse at the lower edge
    move(place);
    if (!isVisible()) {
        raise();
        show();
    }
}

void DropHint::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(palette().color(QPalette::Mid));
    painter.setBrush(palette().color(QPalette::ToolTipBase));
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);

    // + for a copy, → for a move, painted: no font is asked for a sign.
    const QRectF sign(kMargin + 1, (height() - kSign) / 2.0, kSign, kSign);
    const QPointF centre = sign.center();
    painter.setPen(QPen(palette().color(QPalette::Highlight), 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawLine(QPointF(sign.left() + 1, centre.y()), QPointF(sign.right() - 1, centre.y()));
    if (m_effect == core::DropEffect::Copy) {
        painter.drawLine(QPointF(centre.x(), sign.top() + 1), QPointF(centre.x(), sign.bottom() - 1));
    } else {
        painter.drawLine(QPointF(sign.right() - 5, centre.y() - 4), QPointF(sign.right() - 1, centre.y()));
        painter.drawLine(QPointF(sign.right() - 5, centre.y() + 4), QPointF(sign.right() - 1, centre.y()));
    }
    painter.setPen(palette().color(QPalette::ToolTipText));
    painter.drawText(rect().adjusted(kMargin + kSign + kMargin, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, m_text);
}

} // namespace duo::app
