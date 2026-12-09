#include "transfer_status_button.h"

#include <QApplication>
#include <QPainter>
#include <QStyleOption>

#include "transfer_attention.h"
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
    bool newer = false;
    for (const core::TransferTaskInfo &task : tasks) {
        newer = newer || task.id > m_resultTask;
        if (core::isActiveTransferState(task.state)) {
            ++active;
            if (transferNeedsDecision(task))
                decision = true;
            if (!current || (current->state != core::TransferState::Running
                             && task.state == core::TransferState::Running))
                current = &task;
        } else if (transferHasProblem(task)) {
            problem = true;
        }
    }

    if (!m_result.isEmpty() && (current || newer)) {
        clearResult(); // a new transfer replaces the result at once
        return;        // clearResult() has looked again
    }
    m_decision = decision;
    m_problem = !current && m_result.isEmpty() && problem;
    if (current) {
        m_text = decision ? tr("Decision needed") : TransferTexts::summary(*current);
        if (active > 1)
            m_text += tr("  +%1").arg(active - 1);
        m_percent = decision ? -1 : TransferTexts::percent(*current);
    } else if (!m_result.isEmpty()) {
        m_text = m_result;
        m_percent = -1;
    } else if (problem) {
        m_text = tr("Transfers: something failed");
        m_percent = -1;
    }
    setVisible(current || problem || !m_result.isEmpty());
    setText(m_text);
    // A result cut with "…" is whole in the tooltip (design section 7).
    setToolTip(!current && !m_result.isEmpty() ? m_text : tr("Transfers: show the list"));
    updateGeometry();
    update();
}

void TransferStatusButton::showResult(const QString &text, quint64 taskId)
{
    if (text.isEmpty())
        return;
    if (m_result.isEmpty())
        qApp->installEventFilter(this);
    m_result = text;
    m_resultTask = taskId;
    m_resultClock.invalidate();
    if (window()->isActiveWindow())
        m_resultClock.start();
    refreshFromQueue();
}

void TransferStatusButton::clearResult()
{
    if (m_result.isEmpty())
        return;
    m_result.clear();
    qApp->removeEventFilter(this);
    refreshFromQueue();
}

namespace {

// A widget of the DUO window, or of a menu or popup opened from it.
bool belongsTo(const QWidget *widget, const QWidget *window)
{
    for (const QWidget *top = widget->window(); top;
         top = top->parentWidget() ? top->parentWidget()->window() : nullptr) {
        if (top == window)
            return true;
    }
    return false;
}

} // namespace

bool TransferStatusButton::eventFilter(QObject *watched, QEvent *event)
{
    const QEvent::Type type = event->type();
    if (type != QEvent::MouseButtonPress && type != QEvent::KeyPress
        && type != QEvent::WindowActivate)
        return false;
    auto *widget = qobject_cast<QWidget *>(watched);
    if (!widget || !belongsTo(widget, window()))
        return false;
    if (!m_resultClock.isValid()) {
        // The window was in the background: the result is seen from now on.
        if (window()->isActiveWindow() || type == QEvent::WindowActivate)
            m_resultClock.start();
        return false;
    }
    // A click on the block itself is handled by its own click (it only puts the result away).
    if (type == QEvent::WindowActivate || widget == this
        || m_resultClock.elapsed() < kResultMinMs)
        return false;
    clearResult();
    return false; // the click or key still does its own job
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
