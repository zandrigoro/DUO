#include "transfer_looks.h"

#include <QHelpEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>

namespace duo::app {

QFont strongFont(QFont font)
{
    font.setWeight(QFont::DemiBold);
    if (font.family() == QLatin1String("Segoe UI"))
        font.setFamily(QStringLiteral("Segoe UI Semibold"));
    return font;
}

TransferColors::TransferColors(const QPalette &palette)
{
    const bool dark = palette.color(QPalette::Window).lightness() < 128;
    running = dark ? QColor(0x4e, 0xa1, 0xff) : QColor(0x1a, 0x73, 0xd1);
    choice = dark ? QColor(0x2f, 0x2f, 0x2f) : QColor(0xf7, 0xf7, 0xf7);
    choiceLine = dark ? QColor(0x3c, 0x3c, 0x3c) : QColor(0xd2, 0xd2, 0xd2);
    choiceHot = dark ? QColor(0x36, 0x3b, 0x42) : QColor(0xe6, 0xf0, 0xfa);
    choiceHotLine = dark ? QColor(0x4e, 0x7f, 0xb8) : QColor(0x5b, 0x93, 0xd0);
    track = dark ? QColor(0x3a, 0x3a, 0x3a) : QColor(0xd6, 0xd6, 0xd6);
    bad = dark ? QColor(0xff, 0x8a, 0x8a) : QColor(0xc4, 0x2b, 0x1c);
    waiting = dark ? QColor(0xf0, 0xa0, 0x50) : QColor(0x9a, 0x52, 0x00);
    forGood = dark ? QColor(0xff, 0x9a, 0x6b) : QColor(0xb8, 0x43, 0x00);
    notDone = dark ? QColor(0xe0, 0xb0, 0x70) : QColor(0x80, 0x55, 0x00);
    quiet = dark ? QColor(0xb5, 0xb5, 0xb5) : QColor(0x5c, 0x5c, 0x5c);
}

QString transferLink(const QString &text)
{
    return QStringLiteral("<a href=\"open\">%1</a>").arg(text.toHtmlEscaped());
}

FlatIconButton::FlatIconButton(QWidget *parent)
    : QAbstractButton(parent)
{
    setFixedSize(28, 22);
    setFocusPolicy(Qt::TabFocus);
    setAttribute(Qt::WA_Hover);
}

void FlatIconButton::paintGround(QPainter &painter, const QColor &ground)
{
    const bool hot = underMouse() || isDown();
    if (!hot && !hasFocus())
        return;
    const QColor usual = TransferColors(palette()).track;
    painter.setPen(hasFocus() ? QPen(palette().color(QPalette::Active, QPalette::Accent), 1) : QPen(Qt::NoPen));
    painter.setBrush(hot ? QBrush(ground.isValid() ? ground : usual) : QBrush(Qt::NoBrush));
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
}

DismissButton::DismissButton(const QString &toolTip, QWidget *parent)
    : FlatIconButton(parent)
{
    setToolTip(toolTip);
    setAccessibleName(toolTip);
}

void DismissButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    paintGround(painter);
    const QPointF centre = QRectF(rect()).center();
    painter.setPen(QPen(palette().color(QPalette::WindowText), 1.4, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(centre + QPointF(-3.5, -3.5), centre + QPointF(3.5, 3.5));
    painter.drawLine(centre + QPointF(-3.5, 3.5), centre + QPointF(3.5, -3.5));
}

TextLink::TextLink(const QString &text, QWidget *parent)
    : QAbstractButton(parent)
{
    setText(text);
    setFocusPolicy(Qt::TabFocus);
    setAttribute(Qt::WA_Hover);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
}

int TextLink::linkLeft() const
{
    return fontMetrics().horizontalAdvance(QStringLiteral(" · "));
}

QColor TextLink::color() const
{
    return underMouse() ? palette().color(QPalette::Active, QPalette::Accent) : palette().color(QPalette::WindowText);
}

QSize TextLink::sizeHint() const
{
    return {linkLeft() + fontMetrics().horizontalAdvance(text()) + 2, fontMetrics().height() + 2};
}

bool TextLink::hitButton(const QPoint &at) const
{
    return rect().adjusted(linkLeft(), 0, 0, 0).contains(at);
}

void TextLink::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
        click(); // as a link; a button alone knows only Space
    else
        QAbstractButton::keyPressEvent(event);
}

void TextLink::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    constexpr int kFlags = Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine;
    painter.setPen(palette().color(QPalette::WindowText));
    painter.drawText(rect(), kFlags, QStringLiteral(" · "));
    const QRect link = rect().adjusted(linkLeft(), 0, 0, 0);
    QFont underlined = font();
    underlined.setUnderline(true);
    painter.setFont(underlined);
    painter.setPen(color());
    painter.drawText(link, kFlags, text());
    if (hasFocus()) {
        painter.setPen(palette().color(QPalette::Active, QPalette::Accent));
        painter.drawRect(link.adjusted(-1, 0, -1, -1));
    }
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

void ElidedLabel::setText(const TextToFit &text)
{
    if (m_text == text)
        return;
    m_text = text;
    setAccessibleName(text.text);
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

void ElidedLabel::setHeadColor(const QColor &color)
{
    if (m_headColor == color)
        return;
    m_headColor = color;
    update();
}

QFont ElidedLabel::headFont() const
{
    return m_headFont.value_or(font()); // nothing bold in a line (task 033)
}

void ElidedLabel::setHeadFont(const QFont &font)
{
    m_headFont = font;
    updateGeometry();
    update();
}

int ElidedLabel::textWidth(const QString &text, qsizetype head) const
{
    const int strong = head > 0 ? QFontMetrics(headFont()).horizontalAdvance(text.left(head)) : 0;
    return strong + fontMetrics().horizontalAdvance(text.mid(head));
}

bool ElidedLabel::isCut() const
{
    return textWidth(m_text.text, m_text.head) > width();
}

FittedText ElidedLabel::fitted() const
{
    return fitText(m_text, width(), [this](const QString &text, qsizetype head) { return textWidth(text, head); });
}

QString ElidedLabel::shownText() const
{
    return fitted().text;
}

QSize ElidedLabel::sizeHint() const
{
    return {m_text.text.isEmpty() ? 0 : textWidth(m_text.text, m_text.head) + 2, fontMetrics().height()};
}

QSize ElidedLabel::minimumSizeHint() const
{
    return {m_text.text.isEmpty() ? 0 : 1, fontMetrics().height()};
}

void ElidedLabel::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    constexpr int kFlags = Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine;
    const QColor usual = palette().color(QPalette::WindowText);
    const FittedText shown = fitted();
    QRect room = rect();
    if (shown.head > 0) { // the strong part first
        const QString head = shown.text.left(shown.head);
        painter.setFont(headFont());
        painter.setPen(m_headColor.isValid() ? m_headColor : usual);
        painter.drawText(room, kFlags, head);
        room.setLeft(room.left() + QFontMetrics(headFont()).horizontalAdvance(head));
        painter.setFont(font());
    }
    painter.setPen(m_color.isValid() ? m_color : usual);
    painter.drawText(room, kFlags, shown.text.mid(shown.head));
}

bool ElidedLabel::event(QEvent *event)
{
    if (event->type() != QEvent::ToolTip)
        return QWidget::event(event);
    QStringList lines;
    if (isCut())
        lines << m_text.text;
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
