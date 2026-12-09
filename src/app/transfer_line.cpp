#include "transfer_line.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>

#include <algorithm>

#include "transfer_looks.h"

namespace duo::app {

namespace {

// The columns of the mockup.
constexpr int kKindWidth = 124; // with the dot
constexpr int kBytesWidth = 150;
constexpr int kPercentWidth = 44;
constexpr int kLeftWidth = 72;
constexpr int kButtonWidth = 100;
constexpr int kColumnGap = 12;
constexpr int kDotGap = 8;

} // namespace

StateDot::StateDot(QWidget *parent)
    : QWidget(parent)
{
    setFixedSize(kSide, kSide);
}

void StateDot::setState(TransferTexts::State state)
{
    if (state == m_state)
        return;
    m_state = state;
    update();
}

void StateDot::paintEvent(QPaintEvent *)
{
    using State = TransferTexts::State;
    if (m_state == State::Idle)
        return;
    const TransferColors colors(palette());
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(m_state == State::Running   ? colors.running
                     : m_state == State::Waiting ? colors.waitingDot
                     : m_state == State::Done    ? colors.doneDot
                                                 : colors.failedDot);
    painter.drawEllipse(rect());
}

QFont withTabularDigits(QFont font)
{
    font.setFeature(QFont::Tag("tnum"), 1);
    return font;
}

TransferLine::TransferLine(int buttonHeight, QWidget *parent)
    : QWidget(parent)
{
    setFont(withTabularDigits(font()));
    setMaximumWidth(kMaximumWidth);
    auto *line = new QHBoxLayout(this);
    line->setContentsMargins(0, 0, 0, 0);
    line->setSpacing(kColumnGap);

    m_kindCell = new QWidget(this);
    auto *kind = new QHBoxLayout(m_kindCell);
    kind->setContentsMargins(0, 0, 0, 0);
    kind->setSpacing(kDotGap);
    m_dot = new StateDot(m_kindCell);
    kind->addWidget(m_dot);
    m_kind = new ElidedLabel(m_kindCell);
    QFont bold = font();
    bold.setBold(true);
    m_kind->setFont(bold);
    kind->addWidget(m_kind);
    kind->addStretch(1);
    int kindWidth = kKindWidth;
    for (const QString &text : TransferTexts::rowKinds())
        kindWidth = std::max(kindWidth, StateDot::kSide + kDotGap + QFontMetrics(bold).horizontalAdvance(text) + 2);
    m_kindCell->setFixedWidth(kindWidth);
    line->addWidget(m_kindCell);

    auto *what = new QHBoxLayout;
    what->setSpacing(0);
    m_what = new ElidedLabel(this);
    what->addWidget(m_what);
    m_details = new QLabel(this);
    m_details->setTextFormat(Qt::RichText);
    m_details->setText(QStringLiteral("&nbsp;· ") + transferLink(TransferTexts::detailsLink()));
    m_details->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    m_details->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    m_details->hide();
    what->addWidget(m_details);
    what->addStretch(1);
    line->addLayout(what, 1);

    m_bytes = addCell(line, kBytesWidth, true);
    m_percent = addCell(line, kPercentWidth, true);
    m_left = addCell(line, kLeftWidth, false);

    m_buttonCell = new QWidget(this);
    m_buttonCell->setFixedSize(kButtonWidth, buttonHeight);
    auto *button = new QHBoxLayout(m_buttonCell);
    button->setContentsMargins(0, 0, 0, 0);
    button->addStretch(1);
    m_button = new QPushButton(m_buttonCell);
    m_button->setFocusPolicy(Qt::TabFocus);
    m_button->setAutoDefault(false);
    m_button->setFixedHeight(buttonHeight);
    button->addWidget(m_button);
    line->addWidget(m_buttonCell);
    setFixedHeight(buttonHeight);

    connect(m_details, &QLabel::linkActivated, this, &TransferLine::detailsWanted);
    connect(m_button, &QPushButton::clicked, this, &TransferLine::buttonClicked);
}

ElidedLabel *TransferLine::addCell(QHBoxLayout *line, int width, bool rightAligned)
{
    auto *cell = new QWidget(this);
    cell->setFixedWidth(width);
    auto *inner = new QHBoxLayout(cell);
    inner->setContentsMargins(0, 0, 0, 0);
    if (rightAligned)
        inner->addStretch(1);
    auto *label = new ElidedLabel(cell);
    inner->addWidget(label);
    if (!rightAligned)
        inner->addStretch(1);
    line->addWidget(cell);
    return label;
}

void TransferLine::setRow(const TransferTexts::Row &row, bool atWork, const QString &button)
{
    m_row = row;
    m_dot->setState(row.state);
    m_kind->setText(row.kind);
    m_what->setText(row.what, row.tail);
    m_what->setToolTip(row.toolTip);
    m_details->setVisible(row.details);
    m_bytes->setText(row.bytes);
    m_percent->setText(row.percent);
    m_left->setText(row.left);
    m_button->setText(button);
    m_button->setVisible(!button.isEmpty());
    m_atWork = atWork;
    applyColors();
    fitText();
}

void TransferLine::fitText()
{
    const bool free = !m_atWork || (m_row.bytes.isEmpty() && m_row.percent.isEmpty() && m_row.left.isEmpty());
    const int columns = m_kindCell->width() + kBytesWidth + kPercentWidth + kLeftWidth + kButtonWidth + 5 * kColumnGap;
    const int text = m_what->sizeHint().width() + (m_row.details ? m_details->sizeHint().width() : 0);
    const bool numbers = !free || text <= width() - columns;
    for (const ElidedLabel *label : {m_bytes, m_percent, m_left})
        label->parentWidget()->setVisible(numbers);
    m_buttonCell->setVisible(numbers || !m_button->isHidden());
}

void TransferLine::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    fitText();
}

void TransferLine::applyColors()
{
    using Tone = TransferTexts::Row::Tone;
    const TransferColors colors(palette());
    m_kind->setColor(m_row.tone == Tone::Bad ? colors.bad : QColor());
    m_what->setColor(m_row.tone == Tone::Bad ? colors.bad : m_row.tone == Tone::Quiet ? colors.quiet : QColor());
    for (ElidedLabel *label : {m_bytes, m_percent, m_left})
        label->setColor(colors.quiet);
}

void TransferLine::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && m_button)
        applyColors();
}

QList<int> TransferLine::columnEdges() const
{
    QList<int> edges; // -1: the text goes on over this column
    for (const QWidget *cell : {m_kindCell, static_cast<QWidget *>(m_what), m_bytes->parentWidget(),
                                m_percent->parentWidget(), m_left->parentWidget(), m_buttonCell})
        edges << (cell->isHidden() ? -1 : cell->mapToGlobal(QPoint(0, 0)).x());
    return edges;
}

} // namespace duo::app
