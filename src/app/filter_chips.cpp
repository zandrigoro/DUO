#include "filter_chips.h"

#include "drop_arrow_button.h"
#include "filter_popup.h"
#include "filter_texts.h"

#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QToolTip>
#include <QVBoxLayout>

namespace duo::app {

namespace {

constexpr int kChipMaxWidth = 190; // logical pixels, as the mockup
constexpr int kListMaxWidth = 420;
constexpr int kGap = 6;
constexpr int kPadLeft = 9;
constexpr int kCross = 16; // the ✕ area at the right end
constexpr int kPadRight = 3;

QColor mixed(const QColor &a, const QColor &b, qreal amount)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * amount, a.greenF() + (b.greenF() - a.greenF()) * amount,
                            a.blueF() + (b.blueF() - a.blueF()) * amount);
}

} // namespace

QString FilterChip::text() const
{
    return FilterTexts::chip(name, value);
}

// --- FilterChipsPopup.

FilterChipsPopup::FilterChipsPopup(QWidget *parent)
    : QFrame(parent, Qt::Popup)
{
    setObjectName(QStringLiteral("filterChipsPopup"));
    setAttribute(Qt::WA_DeleteOnClose);
    setFrameShape(QFrame::StyledPanel);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 6, 6, 6);
    m_chips = new FilterChips(true, this);
    layout->addWidget(m_chips);
    connect(m_chips, &FilterChips::removeRequested, this, &FilterChipsPopup::removeRequested);
    connect(m_chips, &FilterChips::chipClicked, this, [this](core::FileListColumn column) {
        close();
        emit chipClicked(column);
    });
}

void FilterChipsPopup::setChips(const QList<FilterChip> &chips)
{
    if (chips.isEmpty()) {
        close();
        return;
    }
    m_chips->setChips(chips);
    adjustSize();
    if (isVisible())
        move(m_topRight - QPoint(width() - 1, 0));
}

void FilterChipsPopup::popup(const QPoint &globalTopRight)
{
    m_topRight = globalTopRight;
    adjustSize();
    QPoint topLeft = globalTopRight - QPoint(width() - 1, 0);
    if (const QScreen *screen = QGuiApplication::screenAt(globalTopRight)) {
        const QRect available = screen->availableGeometry();
        topLeft.setX(std::max(available.left(), topLeft.x()));
    }
    move(topLeft);
    show();
}

// --- FilterChips.

FilterChips::FilterChips(bool listMode, QWidget *parent)
    : QWidget(parent)
    , m_listMode(listMode)
{
    setObjectName(listMode ? QStringLiteral("filterChipsList") : QStringLiteral("filterChips"));
    setMouseTracking(true);
    if (!listMode) {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_allButton = new DropArrowButton(DropArrowButton::Sign::UpDown, this);
        m_allButton->setObjectName(QStringLiteral("allFiltersButton"));
        m_allButton->setToolTip(FilterTexts::allFilters());
        m_allButton->setAccessibleName(FilterTexts::allFilters());
        m_allButton->hide();
        connect(m_allButton, &QToolButton::clicked, this, &FilterChips::showAllPopup);
    }
}

void FilterChips::setChips(const QList<FilterChip> &chips)
{
    if (m_chips == chips)
        return;
    m_chips = chips;
    layoutChips();
    updateGeometry();
    update();
    if (m_popup)
        m_popup->setChips(m_chips);
}

int FilterChips::chipHeight() const
{
    return fontMetrics().height() + 4;
}

int FilterChips::chipWidth(int index) const
{
    // +2: elidedText() measures with fractional advances and would cut a text given exactly
    // its rounded horizontalAdvance().
    const int text = fontMetrics().horizontalAdvance(m_chips[index].text()) + 2;
    const int width = kPadLeft + text + 4 + kCross + kPadRight;
    return std::min(width, m_listMode ? kListMaxWidth : kChipMaxWidth);
}

void FilterChips::layoutChips()
{
    m_rects.clear();
    const int height = chipHeight();
    const int top = std::max(0, (this->height() - height) / 2);
    if (m_listMode) {
        int y = 0;
        for (int i = 0; i < m_chips.size(); ++i) {
            m_rects.append(QRect(0, y, chipWidth(i), height));
            y += height + 5;
        }
        m_shown = static_cast<int>(m_chips.size());
        return;
    }
    // All of them when they fit; else as many as fit whole before the ⌃⌄ button.
    int total = 0;
    for (int i = 0; i < m_chips.size(); ++i)
        total += (i > 0 ? kGap : 0) + chipWidth(i);
    const bool overflow = total > width();
    const QSize button = m_allButton->sizeHint();
    const int room = overflow ? width() - button.width() - kGap : width();
    int x = 0;
    for (int i = 0; i < m_chips.size(); ++i) {
        const int w = chipWidth(i);
        if (x + w > room)
            break;
        m_rects.append(QRect(x, top, w, height));
        x += w + kGap;
    }
    m_shown = static_cast<int>(m_rects.size());
    m_allButton->setVisible(overflow);
    if (overflow)
        m_allButton->setGeometry(QRect(QPoint(width() - button.width(), (this->height() - button.height()) / 2), button)); // the end of the row, as with the tabs
    if (!overflow && m_popup)
        m_popup->close();
}

QRect FilterChips::chipRect(int index) const
{
    return index >= 0 && index < m_rects.size() ? m_rects[index] : QRect();
}

QRect FilterChips::crossRect(int index) const
{
    const QRect chip = chipRect(index);
    return chip.isEmpty() ? QRect() : QRect(chip.right() - kPadRight - kCross + 1, chip.top(), kCross, chip.height());
}

QString FilterChips::shownText(int index) const
{
    const QRect chip = chipRect(index);
    if (chip.isEmpty())
        return {};
    const int room = chip.width() - kPadLeft - 4 - kCross - kPadRight;
    return fontMetrics().elidedText(m_chips[index].text(), Qt::ElideRight, room);
}

QSize FilterChips::sizeHint() const
{
    if (m_listMode) {
        int width = 0;
        for (int i = 0; i < m_chips.size(); ++i)
            width = std::max(width, chipWidth(i));
        const auto count = static_cast<int>(m_chips.size());
        return {width, count * chipHeight() + std::max(0, count - 1) * 5};
    }
    // The row gives the chips the room left after the field and the buttons; they do not ask for more.
    return minimumSizeHint();
}

QSize FilterChips::minimumSizeHint() const
{
    if (m_listMode)
        return sizeHint();
    // As narrow as the ⌃⌄ button: chips hide whole, the row stays one line.
    return {m_chips.isEmpty() ? 0 : m_allButton->sizeHint().width(),
            std::max(chipHeight(), m_allButton->sizeHint().height())};
}

void FilterChips::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    layoutChips();
}

void FilterChips::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QPalette colors = palette();
    const bool dark = colors.color(QPalette::Window).lightness() < 128;
    const QColor accent = colors.color(QPalette::Accent);
    const QColor base = colors.color(QPalette::Window);
    const QColor fill = mixed(base, accent, dark ? 0.28 : 0.14);
    const QColor border = mixed(base, accent, dark ? 0.62 : 0.55);
    const QColor label = dark ? mixed(accent, Qt::white, 0.55) : accent.darker(125);
    const QColor text = colors.color(QPalette::Text);
    const QFontMetrics metrics = fontMetrics();
    for (int i = 0; i < m_shown; ++i) {
        const QRectF chip = QRectF(m_rects[i]).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setPen(QPen(border, 1));
        painter.setBrush(fill);
        painter.drawRoundedRect(chip, chip.height() / 2, chip.height() / 2);
        const QRect area(m_rects[i].left() + kPadLeft, m_rects[i].top(), m_rects[i].width() - kPadLeft - 4 - kCross - kPadRight,
                         m_rects[i].height());
        // "Size:" in the light accent, the value in the text colour; cut with … as one text.
        const QString shown = shownText(i);
        const QString head = m_chips[i].text().left(m_chips[i].text().size() - m_chips[i].value.size());
        painter.setPen(label);
        if (shown.startsWith(head) && !head.isEmpty()) {
            painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter, head);
            painter.setPen(text);
            painter.drawText(area.adjusted(metrics.horizontalAdvance(head), 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter,
                             shown.mid(head.size()));
        } else {
            painter.drawText(area, Qt::AlignLeft | Qt::AlignVCenter, shown);
        }
        const QRect cross = crossRect(i);
        paintCross(painter, QRectF(cross.center().x() - 3.5, cross.center().y() - 3, 7, 7), label);
    }
}

void FilterChips::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;
    const QPoint point = event->position().toPoint();
    for (int i = 0; i < m_shown; ++i) {
        if (!m_rects[i].contains(point))
            continue;
        const core::FileListColumn column = m_chips[i].column;
        if (crossRect(i).contains(point))
            emit removeRequested(column);
        else
            emit chipClicked(column);
        return;
    }
}

bool FilterChips::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip) {
        const auto *help = static_cast<QHelpEvent *>(event);
        for (int i = 0; i < m_shown; ++i) {
            if (!m_rects[i].contains(help->pos()))
                continue;
            QToolTip::showText(help->globalPos(),
                               crossRect(i).contains(help->pos()) ? FilterTexts::removeFilter(m_chips[i].text())
                                                                  : m_chips[i].text(),
                               this, m_rects[i]);
            return true;
        }
        QToolTip::hideText();
        event->ignore();
        return true;
    }
    return QWidget::event(event);
}

void FilterChips::showAllPopup()
{
    if (m_popup) {
        m_popup->close();
        return;
    }
    auto *popup = new FilterChipsPopup(this);
    m_popup = popup;
    connect(popup, &FilterChipsPopup::removeRequested, this, &FilterChips::removeRequested);
    connect(popup, &FilterChipsPopup::chipClicked, this, &FilterChips::chipClicked);
    popup->setChips(m_chips);
    const QRect button = m_allButton->geometry();
    popup->popup(mapToGlobal(QPoint(button.right(), button.bottom() + 2)));
}

} // namespace duo::app
