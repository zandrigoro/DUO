#include "transfer_looks.h"

#include <QHelpEvent>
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
    choice = dark ? QColor(0x2f, 0x2f, 0x2f) : QColor(0xf7, 0xf7, 0xf7);
    choiceLine = dark ? QColor(0x3c, 0x3c, 0x3c) : QColor(0xd2, 0xd2, 0xd2);
    choiceHot = dark ? QColor(0x36, 0x3b, 0x42) : QColor(0xe6, 0xf0, 0xfa);
    choiceHotLine = dark ? QColor(0x4e, 0x7f, 0xb8) : QColor(0x5b, 0x93, 0xd0);
    waitingDot = dark ? QColor(0xe8, 0x95, 0x4a) : QColor(0xd9, 0x7a, 0x1e);
    doneDot = dark ? QColor(0x57, 0xab, 0x5a) : QColor(0x3a, 0x92, 0x3e);
    failedDot = dark ? QColor(0xe5, 0x53, 0x4b) : QColor(0xcf, 0x2d, 0x22);
    track = dark ? QColor(0x3a, 0x3a, 0x3a) : QColor(0xd6, 0xd6, 0xd6);
    bad = dark ? QColor(0xff, 0x8a, 0x8a) : QColor(0xc4, 0x2b, 0x1c);
    badRest = dark ? QColor(0xe3, 0x9a, 0x95) : QColor(0xa0, 0x3c, 0x32);
    waitingRest = dark ? QColor(0xd9, 0xa8, 0x78) : QColor(0x85, 0x5a, 0x24);
    waiting = dark ? QColor(0xf0, 0xa0, 0x50) : QColor(0x9a, 0x52, 0x00);
    forGood = dark ? QColor(0xff, 0x9a, 0x6b) : QColor(0xb8, 0x43, 0x00);
    notDone = dark ? QColor(0xe0, 0xb0, 0x70) : QColor(0x80, 0x55, 0x00);
    quiet = dark ? QColor(0xb5, 0xb5, 0xb5) : QColor(0x5c, 0x5c, 0x5c);
}

QString transferLink(const QString &text)
{
    return QStringLiteral("<a href=\"open\">%1</a>").arg(text.toHtmlEscaped());
}

void paintCard(QWidget *card, bool focused)
{
    QPainter painter(card);
    painter.setRenderHint(QPainter::Antialiasing);
    const QPalette &palette = card->palette();
    const bool dark = palette.color(QPalette::Window).lightness() < 128;
    QColor line = dark ? QColor(0x42, 0x42, 0x42) : QColor(0xc4, 0xc4, 0xc4);
    if (focused)
        line = palette.color(QPalette::Active, QPalette::Accent);
    painter.setPen(QPen(line, 1));
    painter.setBrush(dark ? palette.color(QPalette::Window).lighter(125) : QColor(Qt::white));
    painter.drawRoundedRect(QRectF(card->rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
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

void ElidedLabel::setHead(qsizetype length, const QColor &color)
{
    if (m_head == length && m_headColor == color)
        return;
    m_head = length;
    m_headColor = color;
    updateGeometry();
    update();
}

QFont ElidedLabel::headFont() const
{
    QFont strong = font();
    strong.setWeight(QFont::DemiBold);
    return strong;
}

int ElidedLabel::textWidth() const
{
    const int head = m_head > 0 ? QFontMetrics(headFont()).horizontalAdvance(m_text.left(m_head)) : 0;
    return head + fontMetrics().horizontalAdvance(m_text.mid(m_head));
}

bool ElidedLabel::isCut() const
{
    return textWidth() > width();
}

QSize ElidedLabel::sizeHint() const
{
    return {m_text.isEmpty() ? 0 : textWidth() + 2, fontMetrics().height()};
}

QSize ElidedLabel::minimumSizeHint() const
{
    return {m_text.isEmpty() ? 0 : 1, fontMetrics().height()};
}

void ElidedLabel::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    constexpr int kFlags = Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine;
    const QColor color = m_color.isValid() ? m_color : palette().color(QPalette::WindowText);
    const QFontMetrics metrics = fontMetrics();
    if (m_head > 0) { // the strong part first, the rest in what is left
        const QFontMetrics strong(headFont());
        const QString head = m_text.left(m_head);
        painter.setFont(headFont());
        painter.setPen(m_headColor.isValid() ? m_headColor : palette().color(QPalette::WindowText));
        painter.drawText(rect(), kFlags, strong.elidedText(head, Qt::ElideRight, width()));
        const int used = strong.horizontalAdvance(head);
        if (used >= width())
            return;
        painter.setFont(font());
        painter.setPen(color);
        const QRect room = rect().adjusted(used, 0, 0, 0);
        const QString rest = m_text.mid(m_head);
        painter.drawText(room, kFlags, isCut() ? metrics.elidedText(rest, Qt::ElideRight, room.width()) : rest);
        return;
    }
    painter.setPen(color);
    QString shown = m_text;
    if (isCut()) {
        const QString tail = m_text.right(m_tail);
        const int room = width() - metrics.horizontalAdvance(tail);
        shown = m_tail > 0 && room > width() / 5
                    ? metrics.elidedText(m_text.chopped(m_tail), Qt::ElideRight, room) + tail
                    : metrics.elidedText(m_text, Qt::ElideRight, width());
    }
    painter.drawText(rect(), kFlags, shown);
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

} // namespace duo::app
