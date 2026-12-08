#include "transfer_status_button.h"

#include <QPainter>
#include <QStyleOption>

#include "transfer_texts.h"

namespace duo::app {

namespace {

constexpr int kMaxWidth = 460;
constexpr int kPadding = 8;
constexpr int kBarHeight = 2;
const QColor kDecisionColor(0xD9, 0x7A, 0x00); // amber: readable in light and dark themes

} // namespace

TransferStatusButton::TransferStatusButton(core::TransferQueue &queue, QWidget *parent)
    : QAbstractButton(parent)
    , m_queue(queue)
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setToolTip(tr("Transfers: show the list"));
    setAttribute(Qt::WA_Hover);
    hide();
}

void TransferStatusButton::refreshFromQueue()
{
    const QList<core::TransferTaskInfo> tasks = m_queue.tasks();
    const core::TransferTaskInfo *current = nullptr;
    int active = 0;
    bool decision = false;
    bool problem = false;
    for (const core::TransferTaskInfo &task : tasks) {
        if (core::isActiveTransferState(task.state)) {
            ++active;
            if (task.state == core::TransferState::DecisionNeeded)
                decision = true;
            if (!current || (current->state != core::TransferState::Running
                             && task.state == core::TransferState::Running))
                current = &task;
        } else if (task.state == core::TransferState::Failed
                   || (task.state == core::TransferState::Done && !task.failures.isEmpty())) {
            problem = true;
        }
    }

    m_decision = decision;
    m_problem = !current && problem;
    if (current) {
        m_text = decision ? tr("Decision needed") : TransferTexts::summary(*current);
        if (active > 1)
            m_text += tr("  +%1").arg(active - 1);
        m_percent = decision ? -1 : TransferTexts::percent(*current);
    } else if (problem) {
        m_text = tr("Transfers: something failed");
        m_percent = -1;
    }
    setVisible(current || problem);
    setText(m_text);
    updateGeometry();
    update();
}

QSize TransferStatusButton::sizeHint() const
{
    const int width = fontMetrics().horizontalAdvance(m_text) + 2 * kPadding + 4; // no elision by rounding
    return {std::min(width, kMaxWidth), fontMetrics().height() + 4};
}

void TransferStatusButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const QRect area = rect();
    const QPalette &pal = palette();
    if (m_decision) {
        painter.fillRect(area, kDecisionColor);
    } else if (underMouse() || isDown()) {
        painter.fillRect(area, pal.color(QPalette::Midlight));
    }
    QColor textColor = m_decision ? QColor(Qt::black) : pal.color(QPalette::WindowText);
    if (m_problem)
        textColor = kDecisionColor;
    painter.setPen(textColor);
    const QRect textRect = area.adjusted(kPadding, 0, -kPadding, -kBarHeight);
    painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                     fontMetrics().elidedText(m_text, Qt::ElideMiddle, textRect.width()));
    if (m_percent >= 0) {
        const QRect bar(area.left(), area.bottom() - kBarHeight + 1, area.width(), kBarHeight);
        painter.fillRect(bar, pal.color(QPalette::Mid));
        painter.fillRect(QRect(bar.left(), bar.top(), bar.width() * m_percent / 100, bar.height()),
                         pal.color(QPalette::Highlight));
    }
}

} // namespace duo::app
