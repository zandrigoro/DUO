#include "status_message.h"

#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QPushButton>

#include <algorithm>

#include "transfer_looks.h"

namespace duo::app {

using Tone = TransferTexts::Status::Tone;

StatusMessage::StatusMessage(core::TransferQueue &queue, QWidget *parent)
    : QWidget(parent)
    , m_queue(queue)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(10, 0, 10, 0);
    layout->setSpacing(10);
    layout->addStretch(1);
    m_label = new ElidedLabel(this);
    layout->addWidget(m_label);
    m_button = new QPushButton(this);
    m_button->setFocusPolicy(Qt::NoFocus);
    m_button->setAutoDefault(false);
    m_button->setFixedHeight(std::max(kButtonHeight, fontMetrics().height() + 2));
    m_button->hide();
    layout->addWidget(m_button);
    connect(m_button, &QPushButton::clicked, this, [this] { emit taskWanted(m_status.task); });
    connect(m_label, &ElidedLabel::clicked, this, &StatusMessage::listToggled);
    m_noticeTimer.setSingleShot(true);
    connect(&m_noticeTimer, &QTimer::timeout, this, [this] {
        m_notice.clear();
        showStatus();
    });
    refreshFromQueue();
}

QString StatusMessage::shownText() const
{
    return m_label->text();
}

void StatusMessage::refreshFromQueue()
{
    const QList<core::TransferTaskInfo> tasks = m_queue.tasks();
    if (m_result != 0) {
        // A newer transfer replaces the result at once (also one that started and ended
        // between two looks at the queue).
        const bool newer = std::any_of(tasks.begin(), tasks.end(), [this](const core::TransferTaskInfo &task) {
            return task.id > m_result || core::isActiveTransferState(task.state);
        });
        if (newer) {
            clearResult();
            return; // it has looked again
        }
    }
    const TransferTexts::Status status = TransferTexts::status(tasks, m_result);
    if (status.tone != m_status.tone || status.task != m_status.task) {
        m_notice.clear(); // the news matters more
        m_noticeTimer.stop();
    }
    m_status = status;
    showStatus();
}

void StatusMessage::showStatus()
{
    const bool notice = !m_notice.isEmpty();
    const TransferColors colors(palette());
    m_label->setText(notice ? m_notice : m_status.text);
    m_label->setColor(notice                             ? (m_badNotice ? colors.bad : colors.quiet)
                      : m_status.tone == Tone::Waiting ? colors.waiting
                      : m_status.tone == Tone::Failed  ? colors.bad
                                                       : colors.quiet);
    m_label->setClickable(!notice && m_status.task != 0);
    m_button->setText(m_status.button);
    m_button->setVisible(!notice && !m_status.button.isEmpty());
}

void StatusMessage::showNotice(const QString &text, int ms, bool bad)
{
    m_notice = text;
    m_badNotice = bad;
    m_noticeTimer.start(ms);
    showStatus();
}

void StatusMessage::showResult(quint64 task)
{
    if (m_result == 0)
        qApp->installEventFilter(this);
    m_result = task;
    m_resultClock.invalidate();
    if (window()->isActiveWindow())
        m_resultClock.start();
    refreshFromQueue();
}

void StatusMessage::clearResult()
{
    if (m_result == 0)
        return;
    m_result = 0;
    qApp->removeEventFilter(this);
    refreshFromQueue();
}

void StatusMessage::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && m_button)
        showStatus();
}

namespace {

// A widget of the DUO window, or of a menu or window opened from it.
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

bool StatusMessage::eventFilter(QObject *watched, QEvent *event)
{
    const QEvent::Type type = event->type();
    if (type != QEvent::MouseButtonPress && type != QEvent::KeyPress && type != QEvent::WindowActivate)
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
    // A click on the message or its button does its own job: it shows the list.
    if (type == QEvent::WindowActivate || widget == this || isAncestorOf(widget)
        || m_resultClock.elapsed() < kResultMinMs)
        return false;
    clearResult();
    emit resultSeen();
    return false; // the click or key still does its own job
}

} // namespace duo::app
