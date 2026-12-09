#pragma once

#include <QList>
#include <QSet>
#include <QString>

#include "duo/core/transfers/transfer_types.h"

namespace duo::app {

// What the transfers panel lists and when it is open (the author's rules, tasks 024 and
// 024-fix-1). No widgets here, so the tests check the rules themselves.
//
// The panel opens by itself only for a question (a card), and closes once every question is
// answered. Everything else is up to the one toggle, which is there only when the panel holds
// more than the status bar says: a question, two rows and more, or a failure the status bar no
// longer speaks of. Without the toggle the panel is never open.
//
// It lists the tasks at work and the failed ones. A failed task stays until the user closes it,
// or until it was seen (the panel was open with it) and a later task has finished; it never
// leaves an open panel by itself. A task that ended without a failure leaves at once.
class TransfersPanelState
{
public:
    // The tasks of the queue, on each of its changes.
    void update(const QList<core::TransferTaskInfo> &tasks);
    // The finished task whose result the status bar shows, 0: none.
    void setResultShown(quint64 task);

    const QList<quint64> &rows() const { return m_rows; } // from the top: at work, then the failed ones
    bool toggleShown() const;
    bool isOpen() const { return m_open; }
    // The toggle, or Escape in the panel.
    void toggle();
    // The first question, 0: none.
    quint64 questionTask() const { return m_questionTask; }

private:
    struct Failed
    {
        quint64 id = 0;
        quint64 order = 0; // finishedOrder
    };
    void listRows();
    void markSeen();
    void closeWithoutToggle();

    QList<quint64> m_active;
    QList<Failed> m_failed;
    QSet<quint64> m_seen; // of the failed ones
    quint64 m_lastFinished = 0;
    quint64 m_resultShown = 0;
    QList<quint64> m_rows;
    QSet<QString> m_questions; // those that wait; each opens the panel once
    quint64 m_questionTask = 0;
    bool m_open = false;
    bool m_openForQuestion = false;
};

// One question of one task: another question has another key.
QString transferQuestionKey(const core::TransferTaskInfo &task);

} // namespace duo::app
