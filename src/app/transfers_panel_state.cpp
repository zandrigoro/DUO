#include "transfers_panel_state.h"

#include <algorithm>

#include "transfer_attention.h"

namespace duo::app {

QString transferQuestionKey(const core::TransferTaskInfo &task)
{
    const core::TransferQuestion &question = *task.question;
    const QString first = question.files.isEmpty() ? question.folders.value(0).source : question.files.first().source;
    return QStringLiteral("%1|%2|").arg(task.id).arg(question.files.size()) + first;
}

void TransfersPanelState::update(const QList<core::TransferTaskInfo> &tasks)
{
    quint64 lastFinished = 0;
    for (const core::TransferTaskInfo &task : tasks)
        lastFinished = std::max(lastFinished, task.finishedOrder);

    m_rows.clear();
    quint64 finished = 0;
    m_questionTask = 0;
    QSet<QString> questions;
    for (const core::TransferTaskInfo &task : tasks) {
        if (core::isActiveTransferState(task.state))
            m_rows << task.id;
        else if (task.finishedOrder == lastFinished)
            finished = task.id;
        if (transferNeedsDecision(task)) {
            questions << transferQuestionKey(task);
            if (m_questionTask == 0)
                m_questionTask = task.id;
        }
    }
    if (finished != 0)
        m_rows << finished;
    const bool newQuestion = !m_questions.contains(questions);
    m_questions = questions;
    if (newQuestion && !m_open)
        m_open = m_openForQuestion = true;
    if (!toggleShown() || (m_openForQuestion && m_questions.isEmpty()))
        m_open = m_openForQuestion = false;
}

void TransfersPanelState::toggle()
{
    m_open = !m_open && toggleShown();
    m_openForQuestion = m_open && !m_questions.isEmpty();
}

} // namespace duo::app
