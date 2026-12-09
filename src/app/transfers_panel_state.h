#pragma once

#include <QList>
#include <QSet>
#include <QString>

#include "duo/core/transfers/transfer_types.h"

namespace duo::app {

// What the transfers panel lists and when it is open (the author's rules, task 024). No widgets
// here, so the tests check the rules themselves.
//
// The panel opens by itself only for a question (a card), and closes once every question is
// answered. Everything else is up to the one toggle, which is there only when the panel holds
// more than the status bar says: a question, or two rows and more. Without the toggle the panel
// is never open. Of the finished tasks only the one that finished last has a row.
class TransfersPanelState
{
public:
    // The tasks of the queue, on each of its changes.
    void update(const QList<core::TransferTaskInfo> &tasks);

    const QList<quint64> &rows() const { return m_rows; } // from the top: at work, then the finished one
    bool toggleShown() const { return !m_questions.isEmpty() || m_rows.size() > 1; }
    bool isOpen() const { return m_open; }
    // The toggle, or Escape in the panel.
    void toggle();
    // The first question, 0: none.
    quint64 questionTask() const { return m_questionTask; }

private:
    QList<quint64> m_rows;
    QSet<QString> m_questions; // those that wait; each opens the panel once
    quint64 m_questionTask = 0;
    bool m_open = false;
    bool m_openForQuestion = false;
};

// One question of one task: another question has another key.
QString transferQuestionKey(const core::TransferTaskInfo &task);

} // namespace duo::app
