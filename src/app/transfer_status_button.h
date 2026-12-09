#pragma once

#include <QAbstractButton>
#include <QElapsedTimer>

#include "duo/core/transfers/transfer_queue.h"

namespace duo::app {

// The "Transfers" block at the right of the window status bar (task 020): the summary of the
// current task with a thin progress line, "+N" for the other tasks; another colour and
// "Decision needed" when a task waits for an answer. Hidden when nothing needs to be shown
// (no task is active and no finished task needs attention). A click opens the list.
//
// When a task ends well, the block shows its result in the usual colours ("Copied: 371
// files") until the user does something next in the window: the first click or key press at
// least kResultMinMs after the result could be seen (020-fix-5). Mouse moves, scrolling and the
// window only gaining focus do not count; the click or key still does its own job. An
// application event filter is installed only while a result is shown.
class TransferStatusButton : public QAbstractButton
{
    Q_OBJECT

public:
    explicit TransferStatusButton(core::TransferQueue &queue, QWidget *parent = nullptr);

    QSize sizeHint() const override;
    bool needsDecision() const { return m_decision; }
    bool showsProblem() const { return m_problem; }
    bool showsResult() const { return !m_result.isEmpty(); }
    quint64 resultTask() const { return m_resultTask; }
    QString shownText() const { return m_text; }
    // Shows the result of task `taskId`, which ended well; any newer task replaces it (also
    // one that started and ended between two looks at the queue).
    void showResult(const QString &text, quint64 taskId);
    void clearResult();

    static constexpr int kResultMinMs = 1500;
    // Reads the queue again (on its changed()).
    void refreshFromQueue();

protected:
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    core::TransferQueue &m_queue;
    QString m_text;
    int m_percent = -1;
    bool m_decision = false;
    bool m_problem = false;
    QString m_result;
    quint64 m_resultTask = 0;
    QElapsedTimer m_resultClock; // started once the window is active with the result shown
};

} // namespace duo::app
