#include "transfer_line.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QPushButton>

#include <algorithm>

#include "transfer_looks.h"

namespace duo::app {

namespace {

constexpr int kColumnGap = 12;

// The verb and what it is about: one text. The verb belongs to what is cut last.
TextToFit textOf(const TransferTexts::Row &row)
{
    const qsizetype before = row.kind.size() + 1; // the verb and the space
    return {.text = row.text(),
            .head = row.kind.size(),
            .places = row.places > 0 ? before + row.places : 0,
            .tail = row.tail,
            .names = row.names};
}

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

    auto *text = new QHBoxLayout;
    text->setSpacing(0);
    m_text = new ElidedLabel(this);
    QFont bold = font();
    bold.setBold(true);
    m_text->setHeadFont(bold);
    text->addWidget(m_text);
    m_details = new TextLink(TransferTexts::detailsLink(), this);
    m_details->hide();
    text->addWidget(m_details);
    text->addStretch(1);
    line->addLayout(text, 1);

    // As wide as their widest text in this font, not more: the places need the room.
    const QFontMetrics metrics(font());
    int bytesWidth = 0;
    for (const QString &bytes : TransferTexts::widestBytes())
        bytesWidth = std::max(bytesWidth, metrics.horizontalAdvance(bytes) + 2);
    m_bytes = addCell(line, bytesWidth, true);
    m_percent = addCell(line, metrics.horizontalAdvance(TransferTexts::widestPercent()) + 2, true);
    m_left = addCell(line, metrics.horizontalAdvance(TransferTexts::widestLeft()) + 2, false);

    m_cancel = addButton(line, tr("Cancel"));
    m_retry = addButton(line, TransferTexts::retryLink());
    m_retry->hide();
    for (QPushButton *button : {m_cancel, m_retry})
        button->setFixedHeight(buttonHeight);
    m_dismiss = new DismissButton(tr("Remove from the panel"), this);
    m_dismiss->hide();
    line->addWidget(m_dismiss);
    setFixedHeight(buttonHeight);

    connect(m_details, &TextLink::clicked, this, &TransferLine::detailsWanted);
    connect(m_cancel, &QPushButton::clicked, this, &TransferLine::cancelClicked);
    connect(m_retry, &QPushButton::clicked, this, &TransferLine::retryClicked);
    connect(m_dismiss, &QAbstractButton::clicked, this, &TransferLine::dismissClicked);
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
    m_dismiss->hide();
    setRow(row, true);
}

void TransferLine::setFinished(const TransferTexts::Row &row, bool retry)
{
    m_cancel->hide();
    m_retry->setVisible(retry);
    m_dismiss->show();
    setRow(row, false);
}

void TransferLine::setRow(const TransferTexts::Row &row, bool atWork)
{
    m_row = row;
    m_atWork = atWork;
    m_text->setText(textOf(row));
    m_text->setToolTip(row.toolTip);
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
        int others = m_cancel->sizeHint().width() + 4 * kColumnGap;
        for (const ElidedLabel *label : {m_bytes, m_percent, m_left})
            others += label->parentWidget()->width();
        numbers = m_text->sizeHint().width() <= width() - others;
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
    m_text->setHeadColor(m_row.tone == Tone::Bad       ? colors.bad
                         : m_row.tone == Tone::Waiting ? colors.waiting
                                                       : QColor());
}

void TransferLine::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && m_dismiss)
        applyColors();
}

QList<int> TransferLine::columnEdges() const
{
    QList<int> edges; // -1: the text goes on over this column
    for (const QWidget *cell : {static_cast<QWidget *>(m_text), m_bytes->parentWidget(), m_percent->parentWidget(),
                                m_left->parentWidget(), static_cast<QWidget *>(m_cancel)})
        edges << (cell->isHidden() ? -1 : cell->mapToGlobal(QPoint(0, 0)).x());
    return edges;
}

} // namespace duo::app
