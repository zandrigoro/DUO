#include "transfer_line.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>

#include <algorithm>

#include "transfer_looks.h"

namespace duo::app {

namespace {

constexpr int kKindWidth = 96; // or the widest of its texts
constexpr int kColumnGap = 12;

} // namespace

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

    QFont bold = font();
    bold.setBold(true);
    int kindWidth = kKindWidth;
    for (const QString &text : TransferTexts::rowKinds())
        kindWidth = std::max(kindWidth, QFontMetrics(bold).horizontalAdvance(text) + 2);
    m_kind = addCell(line, kindWidth, false);
    m_kind->setFont(bold);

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

    // As wide as their widest text in this font, not more: the places need the room.
    const QFontMetrics metrics(font());
    int bytesWidth = 0;
    for (const QString &text : TransferTexts::widestBytes())
        bytesWidth = std::max(bytesWidth, metrics.horizontalAdvance(text) + 2);
    m_bytes = addCell(line, bytesWidth, true);
    m_percent = addCell(line, metrics.horizontalAdvance(TransferTexts::widestPercent()) + 2, true);
    m_left = addCell(line, metrics.horizontalAdvance(TransferTexts::widestLeft()) + 2, false);

    m_cancel = addButton(line, tr("Cancel"));
    m_retry = addButton(line, TransferTexts::retryLink());
    m_close = addButton(line, TransferTexts::closeLink());
    const int width = std::max(m_retry->sizeHint().width(), m_close->sizeHint().width());
    for (QPushButton *button : {m_retry, m_close}) {
        button->setFixedWidth(width);
        button->hide();
    }
    for (QPushButton *button : {m_cancel, m_retry, m_close})
        button->setFixedHeight(buttonHeight);
    setFixedHeight(buttonHeight);

    connect(m_details, &QLabel::linkActivated, this, &TransferLine::detailsWanted);
    connect(m_cancel, &QPushButton::clicked, this, &TransferLine::cancelClicked);
    connect(m_retry, &QPushButton::clicked, this, &TransferLine::retryClicked);
    connect(m_close, &QPushButton::clicked, this, &TransferLine::closeClicked);
}

QPushButton *TransferLine::addButton(QHBoxLayout *line, const QString &text)
{
    auto *button = new QPushButton(text, this);
    button->setFocusPolicy(Qt::TabFocus);
    button->setAutoDefault(false);
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    line->addWidget(button);
    return button;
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

void TransferLine::setAtWork(const TransferTexts::Row &row)
{
    m_cancel->show();
    m_retry->hide();
    m_close->hide();
    setRow(row, true);
}

void TransferLine::setFinished(const TransferTexts::Row &row, bool retry)
{
    m_cancel->hide();
    m_retry->setVisible(retry);
    m_close->show();
    setRow(row, false);
}

void TransferLine::setRow(const TransferTexts::Row &row, bool atWork)
{
    m_row = row;
    m_atWork = atWork;
    m_kind->setText(row.kind);
    m_what->setText(TextToFit{.text = row.what, .places = row.places, .tail = row.tail, .names = row.names});
    m_what->setToolTip(row.toolTip);
    m_details->setVisible(row.details);
    m_bytes->setText(row.bytes);
    m_percent->setText(row.percent);
    m_left->setText(row.left);
    applyColors();
    fitNumbers();
}

void TransferLine::fitNumbers()
{
    bool numbers = m_atWork;
    if (numbers && m_row.bytes.isEmpty() && m_row.percent.isEmpty() && m_row.left.isEmpty()) {
        int others = m_kind->parentWidget()->width() + m_cancel->sizeHint().width() + 5 * kColumnGap;
        for (const ElidedLabel *label : {m_bytes, m_percent, m_left})
            others += label->parentWidget()->width();
        numbers = m_what->sizeHint().width() <= width() - others;
    }
    for (const ElidedLabel *label : {m_bytes, m_percent, m_left})
        label->parentWidget()->setVisible(numbers);
}

void TransferLine::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    fitNumbers();
}

void TransferLine::applyColors()
{
    using Tone = TransferTexts::Row::Tone;
    const TransferColors colors(palette());
    m_kind->setColor(m_row.tone == Tone::Bad       ? colors.bad
                     : m_row.tone == Tone::Waiting ? colors.waiting
                                                   : QColor());
    m_what->setColor(m_row.tone == Tone::Bad ? colors.bad : m_row.tone == Tone::Quiet ? colors.quiet : QColor());
    for (ElidedLabel *label : {m_bytes, m_percent, m_left})
        label->setColor(colors.quiet);
}

void TransferLine::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && m_close)
        applyColors();
}

QList<int> TransferLine::columnEdges() const
{
    QList<int> edges; // -1: the text goes on over this column
    for (const QWidget *cell : {m_kind->parentWidget(), static_cast<QWidget *>(m_what), m_bytes->parentWidget(),
                                m_percent->parentWidget(), m_left->parentWidget(), static_cast<QWidget *>(m_cancel)})
        edges << (cell->isHidden() ? -1 : cell->mapToGlobal(QPoint(0, 0)).x());
    return edges;
}

} // namespace duo::app
