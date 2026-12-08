#pragma once

#include <QAbstractButton>

#include "duo/core/transfers/transfer_queue.h"

namespace duo::app {

// The "Transfers" block at the right of the window status bar (task 020): the summary of the
// current task with a thin progress line, "+N" for the other tasks; another colour and
// "Decision needed" when a task waits for an answer. Hidden when nothing needs to be shown
// (no task is active and no finished task needs attention). A click opens the list.
class TransferStatusButton : public QAbstractButton
{
    Q_OBJECT

public:
    explicit TransferStatusButton(core::TransferQueue &queue, QWidget *parent = nullptr);

    QSize sizeHint() const override;
    bool needsDecision() const { return m_decision; }
    // Reads the queue again (on its changed()).
    void refreshFromQueue();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    core::TransferQueue &m_queue;
    QString m_text;
    int m_percent = -1;
    bool m_decision = false;
    bool m_problem = false;
};

} // namespace duo::app
