#include "status_message.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QEvent>
#include <QHBoxLayout>
#include <QMenu>
#include <QPainter>
#include <QPushButton>

#include <algorithm>

#include "transfer_line.h"
#include "transfer_looks.h"
#include "transfers_panel.h"

namespace duo::app {

using State = TransferTexts::State;

// ---------------------------------------------------------------- PanelToggle

PanelToggle::PanelToggle(QWidget *parent)
    : FlatIconButton(parent)
{
    set(false, false);
}

void PanelToggle::set(bool open, bool waiting)
{
    m_open = open;
    m_waiting = waiting;
    const QString text = open ? tr("Collapse the panel") : tr("Expand the panel");
    setToolTip(text);
    setAccessibleName(text);
    update();
}

QColor PanelToggle::color() const
{
    return m_waiting ? TransferColors(palette()).waiting : palette().color(QPalette::WindowText);
}

void PanelToggle::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QColor ground;
    if (m_waiting) {
        ground = color();
        ground.setAlpha(60);
    }
    paintGround(painter, ground);
    const QPointF centre = QRectF(rect()).center();
    const qreal tip = m_open ? 1.75 : -1.75;
    const QPointF points[] = {centre + QPointF(-3.5, -tip), centre + QPointF(0, tip), centre + QPointF(3.5, -tip)};
    painter.setPen(QPen(color(), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPolyline(points, 3);
}

// ---------------------------------------------------------------- StatusMessage

StatusMessage::StatusMessage(core::TransferQueue &queue, const core::ActionHistory &history, QWidget *parent)
    : QWidget(parent)
    , m_queue(queue)
    , m_history(history)
{
    setFont(withTabularDigits(font()));
    const int buttonHeight = std::max(kButtonHeight, fontMetrics().height() + 4);
    setFixedHeight(std::max(kBarHeight, buttonHeight + 10)); // one height in every state

    // The toggle is not in the layout: its corner stays free when it is hidden.
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(TransferLine::kLeftMargin, 1, TransferLine::kRightMargin, 0);
    layout->setSpacing(0);
    m_line = new TransferLine(buttonHeight, this);
    layout->addWidget(m_line, 1);
    m_textPage = new QWidget(this);
    auto *text = new QHBoxLayout(m_textPage);
    text->setContentsMargins(0, 0, 0, 0);
    text->setSpacing(0);
    m_label = new ElidedLabel(m_textPage);
    text->addWidget(m_label);
    m_undo = new TextLink(TransferTexts::undoLink(), m_textPage);
    m_redo = new TextLink(TransferTexts::redoLink(), m_textPage);
    text->addWidget(m_undo);
    text->addWidget(m_redo);
    m_details = new TextLink(TransferTexts::detailsLink(), m_textPage);
    m_retry = new TextLink(TransferTexts::retryLink(), m_textPage);
    m_dismiss = new DismissButton(tr("Remove the message"), m_textPage);
    text->addWidget(m_details);
    text->addWidget(m_retry);
    text->addSpacing(4);
    text->addWidget(m_dismiss);
    for (QWidget *action : std::initializer_list<QWidget *>{m_undo, m_redo, m_details, m_retry, m_dismiss})
        action->hide();
    text->addStretch(1);
    layout->addWidget(m_textPage, 1);
    layout->addStretch(0);

    m_toggle = new PanelToggle(this);
    m_toggle->hide();

    connect(m_line, &TransferLine::cancelClicked, this, [this] {
        if (m_status.active > 1)
            m_queue.cancelAll();
        else
            m_queue.cancel(m_status.task);
    });
    connect(m_undo, &QAbstractButton::clicked, this, [this] { emit stepWanted(false); });
    connect(m_redo, &QAbstractButton::clicked, this, [this] { emit stepWanted(true); });
    connect(&m_history, &core::ActionHistory::changed, this, [this] { showStepLinks(!m_notice.isEmpty()); });
    connect(m_details, &QAbstractButton::clicked, this, [this] {
        if (!m_notice.isEmpty())
            emit noticeDetailsWanted();
        else
            emit detailsWanted(m_status.task);
    });
    connect(m_retry, &QAbstractButton::clicked, this, [this] { retryTransfer(m_queue, m_status.task); });
    connect(m_dismiss, &QAbstractButton::clicked, this, [this] { m_queue.remove(m_status.task); });
    connect(m_toggle, &QAbstractButton::clicked, this, &StatusMessage::panelToggled);
    m_noticeTimer.setSingleShot(true);
    connect(&m_noticeTimer, &QTimer::timeout, this, [this] {
        m_notice.clear();
        showStatus();
    });
    refreshFromQueue();
}

QString StatusMessage::shownText() const
{
    if (m_line->isHidden())
        return m_textPage->isHidden() ? QString() : m_label->text();
    const TransferTexts::Row &row = m_status.row;
    QStringList texts{row.text, row.bytes, row.percent, row.left};
    texts.removeAll(QString());
    return texts.join(QStringLiteral(" | "));
}

void StatusMessage::setPanel(const Panel &panel)
{
    m_panel = panel;
    m_toggle->set(panel.open, panel.question);
    m_toggle->setVisible(panel.toggleShown);
    showStatus();
}

bool StatusMessage::inOpenPanel() const
{
    // The result of a task that ended well has no row: it stays here.
    return m_panel.open && m_status.task != 0 && (m_status.active > 0 || m_panel.rows.contains(m_status.task));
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
        const bool gone = !m_queue.task(m_result); // dismissed
        if (newer || gone) {
            clearResult();
            return; // it has looked again
        }
    }
    const TransferTexts::Status status = TransferTexts::status(tasks, m_result);
    if (status.state != m_status.state || status.task != m_status.task) {
        m_notice.clear(); // the news matters more
        m_noticeTimer.stop();
    }
    m_status = status;
    showStatus();
}

void StatusMessage::showStatus()
{
    const bool notice = !m_notice.isEmpty();
    const bool hidden = !notice && inOpenPanel();
    const bool columns = m_status.columns && !notice && !hidden;
    m_line->setVisible(columns);
    m_textPage->setVisible(!columns && !hidden);
    update(); // the progress line
    if (hidden)
        return;
    if (columns) {
        m_line->setAtWork(m_status.row);
        m_line->cancelButton()->setToolTip(m_status.active > 1 ? tr("Cancel all tasks") : QString());
        return;
    }
    const State state = notice ? m_noticeState : m_status.state;
    // Waiting for the user or failed not by the user's will: the whole sentence in orange (task 033).
    const TransferTexts::Line line = notice ? TransferTexts::Line{m_notice, state == State::Failed || state == State::Waiting}
                                            : m_status.line;
    const TransferColors colors(palette());
    m_label->setText(TextToFit{.text = line.text,
                               .head = line.coloured ? line.text.size() : 0,
                               .names = notice ? QStringList() : m_status.names});
    m_label->setToolTip(notice ? QString() : m_status.toolTip);
    m_label->setHeadColor(state == State::Failed || state == State::Waiting ? colors.waiting : QColor());
    showStepLinks(notice);
    m_details->setVisible(notice ? m_noticeDetails : m_status.details);
    m_retry->setVisible(!notice && m_status.retry);
    m_dismiss->setVisible(!notice && m_status.close);
}

void StatusMessage::showStepLinks(bool notice)
{
    // Only for the step that goes next: the link does what the key does.
    const auto show = [this, notice](TextLink *link, bool redo) {
        const core::ActionStep *step = m_history.next(redo);
        const bool shown = step
                           && (notice ? m_noticeStep != 0 && step->id == m_noticeStep
                                      : step->task != 0 && step->task == m_status.task && m_status.active == 0);
        link->setVisible(shown);
        link->setToolTip(shown ? TransferTexts::stepCommand(step, redo) : QString());
    };
    show(m_undo, false);
    show(m_redo, true);
}

void StatusMessage::showNotice(const QString &text, int ms, TransferTexts::State state, quint64 step, bool details)
{
    m_noticeStep = step;
    m_noticeDetails = details;
    m_notice = text;
    m_noticeState = state;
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
    emit resultShown(m_result);
}

void StatusMessage::clearResult()
{
    if (m_result == 0)
        return;
    m_result = 0;
    qApp->removeEventFilter(this);
    refreshFromQueue();
    emit resultShown(0);
}

void StatusMessage::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && m_toggle)
        showStatus();
}

void StatusMessage::contextMenuEvent(QContextMenuEvent *event)
{
    // With one task there is no panel to open: pause and the rest are here too.
    const std::optional<core::TransferTaskInfo> task =
        m_notice.isEmpty() && m_status.active <= 1 && !inOpenPanel() ? m_queue.task(m_status.task) : std::nullopt;
    if (task)
        showTransferMenu(m_queue, *task, this, event->globalPos(),
                         [this](const QString &folder) { emit showFolder(folder); });
}

void StatusMessage::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const TransferColors colors(palette());
    const QColor ground = palette().color(QPalette::Window);
    painter.fillRect(rect(), ground.darker(ground.lightness() < 128 ? 110 : 103));
    painter.fillRect(QRect(0, 0, width(), 1), colors.track);
    if (m_status.columns && m_status.progress > 0 && !inOpenPanel())
        painter.fillRect(QRect(0, 0, width() * m_status.progress / 100, 2), colors.running);
}

void StatusMessage::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    m_toggle->move(width() - 6 - m_toggle->width(), (height() - m_toggle->height()) / 2);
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
    // A click on the message does its own job; a failure waits for it.
    if (type == QEvent::WindowActivate || widget == this || isAncestorOf(widget) || m_status.close
        || m_resultClock.elapsed() < kResultMinMs)
        return false;
    clearResult();
    return false; // the click or key still does its own job
}

} // namespace duo::app
