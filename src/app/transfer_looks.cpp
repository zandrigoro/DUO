#include "transfer_looks.h"

#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>

namespace duo::app {

TransferColors::TransferColors(const QPalette &palette)
{
    const bool dark = palette.color(QPalette::Window).lightness() < 128;
    running = dark ? QColor(0x4e, 0xa1, 0xff) : QColor(0x1a, 0x73, 0xd1);
    done = dark ? QColor(0x5a, 0x8f, 0x5a) : QColor(0x4c, 0x8c, 0x4c);
    failed = QColor(0xd2, 0x5b, 0x5b);
    track = dark ? QColor(0x3a, 0x3a, 0x3a) : QColor(0xd6, 0xd6, 0xd6);
    bad = dark ? QColor(0xff, 0x8a, 0x8a) : QColor(0xc4, 0x2b, 0x1c);
    waiting = dark ? QColor(0xf0, 0xa0, 0x50) : QColor(0x9a, 0x52, 0x00);
    forGood = dark ? QColor(0xff, 0x9a, 0x6b) : QColor(0xb8, 0x43, 0x00);
    notDone = dark ? QColor(0xe0, 0xb0, 0x70) : QColor(0x80, 0x55, 0x00);
    quiet = dark ? QColor(0xb5, 0xb5, 0xb5) : QColor(0x5c, 0x5c, 0x5c);
}

void paintCheckBox(QPainter *painter, const QRect &box, bool checked, const QPalette &palette)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const QRectF frame = QRectF(box).adjusted(0.5, 0.5, -0.5, -0.5);
    if (!checked) {
        painter->setPen(QPen(TransferColors(palette).quiet, 1));
        painter->setBrush(palette.color(QPalette::Base));
        painter->drawRoundedRect(frame, 3, 3);
        painter->restore();
        return;
    }
    // The accent of the active window, also while another program is in front.
    const QColor accent = palette.color(QPalette::Active, QPalette::Accent);
    painter->setPen(QPen(accent, 1));
    painter->setBrush(accent);
    painter->drawRoundedRect(frame, 3, 3);
    QPainterPath tick;
    tick.moveTo(box.left() + box.width() * 0.24, box.top() + box.height() * 0.52);
    tick.lineTo(box.left() + box.width() * 0.43, box.top() + box.height() * 0.71);
    tick.lineTo(box.left() + box.width() * 0.78, box.top() + box.height() * 0.32);
    painter->setBrush(Qt::NoBrush);
    painter->setPen(QPen(accent.lightness() < 150 ? Qt::white : Qt::black, 1.6, Qt::SolidLine,
                         Qt::RoundCap, Qt::RoundJoin));
    painter->drawPath(tick);
    painter->restore();
}

ElidedLabel::ElidedLabel(QWidget *parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
}

void ElidedLabel::setText(const QString &text, qsizetype tail)
{
    if (m_text == text && m_tail == tail)
        return;
    m_text = text;
    m_tail = tail;
    setAccessibleName(text);
    updateGeometry();
    update();
}

void ElidedLabel::setColor(const QColor &color)
{
    if (m_color == color)
        return;
    m_color = color;
    update();
}

void ElidedLabel::setClickable(bool clickable)
{
    m_clickable = clickable;
    setCursor(clickable ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

bool ElidedLabel::isCut() const
{
    return fontMetrics().horizontalAdvance(m_text) > width();
}

QSize ElidedLabel::sizeHint() const
{
    return {m_text.isEmpty() ? 0 : fontMetrics().horizontalAdvance(m_text) + 2, fontMetrics().height()};
}

QSize ElidedLabel::minimumSizeHint() const
{
    return {m_text.isEmpty() ? 0 : 1, fontMetrics().height()};
}

void ElidedLabel::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setPen(m_color.isValid() ? m_color : palette().color(QPalette::WindowText));
    const QFontMetrics metrics = fontMetrics();
    QString shown = m_text;
    if (isCut()) {
        const QString tail = m_text.right(m_tail);
        const int room = width() - metrics.horizontalAdvance(tail);
        shown = m_tail > 0 && room > width() / 5
                    ? metrics.elidedText(m_text.chopped(m_tail), Qt::ElideRight, room) + tail
                    : metrics.elidedText(m_text, Qt::ElideRight, width());
    }
    painter.drawText(rect(), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, shown);
}

bool ElidedLabel::event(QEvent *event)
{
    if (event->type() != QEvent::ToolTip)
        return QWidget::event(event);
    QStringList lines;
    if (isCut())
        lines << m_text;
    if (!toolTip().isEmpty())
        lines << toolTip();
    if (lines.isEmpty())
        QToolTip::hideText();
    else // plain: a file name may look like markup
        QToolTip::showText(static_cast<QHelpEvent *>(event)->globalPos(),
                           QStringLiteral("<p style='white-space:pre-wrap'>%1</p>")
                               .arg(lines.join(QLatin1Char('\n')).toHtmlEscaped()),
                           this);
    return true;
}

void ElidedLabel::mousePressEvent(QMouseEvent *event)
{
    if (!m_clickable || event->button() != Qt::LeftButton)
        event->ignore();
}

void ElidedLabel::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_clickable && event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
        emit clicked();
    else
        event->ignore();
}

} // namespace duo::app
