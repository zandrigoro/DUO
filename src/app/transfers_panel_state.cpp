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
    if (m_open)
        markSeen(); // what was in the open panel until now

    m_active.clear();
    m_failed.clear();
    m_lastFinished = 0;
    m_questionTask = 0;
    QSet<quint64> seen;
    QSet<QString> questions;
    for (const core::TransferTaskInfo &task : tasks) {
        m_lastFinished = std::max(m_lastFinished, task.finishedOrder);
        if (core::isActiveTransferState(task.state)) {
            m_active << task.id;
        } else if (task.hasFailed()) {
            m_failed << Failed{task.id, task.finishedOrder};
            if (m_seen.contains(task.id))
                seen << task.id; // one that is tried again and fails again was not seen
        }
        if (transferNeedsDecision(task)) {
            questions << transferQuestionKey(task);
            if (m_questionTask == 0)
                m_questionTask = task.id;
        }
    }
    m_seen = seen;
    const bool newQuestion = !m_questions.contains(questions);
    m_questions = questions;
    if (newQuestion && !m_open)
        m_open = m_openForQuestion = true;
    if (m_openForQuestion && m_questions.isEmpty())
        m_open = m_openForQuestion = false;
    listRows();
    closeWithoutToggle();
}

void TransfersPanelState::setResultShown(quint64 task)
{
    m_resultShown = task;
    closeWithoutToggle();
}

bool TransfersPanelState::toggleShown() const
{
    if (!m_questions.isEmpty() || m_rows.size() > 1)
        return true;
    return m_rows.size() == 1 && m_active.isEmpty() && m_rows.first() != m_resultShown;
}

void TransfersPanelState::toggle()
{
    if (m_open)
        markSeen();
    m_open = !m_open && toggleShown();
    m_openForQuestion = m_open && !m_questions.isEmpty();
    listRows();
}

void TransfersPanelState::listRows()
{
    m_rows = m_active;
    for (const Failed &task : std::as_const(m_failed)) {
        if (m_open || !m_seen.contains(task.id) || task.order == m_lastFinished)
            m_rows << task.id;
    }
}

void TransfersPanelState::markSeen()
{
    for (const Failed &task : std::as_const(m_failed)) {
        if (m_rows.contains(task.id))
            m_seen << task.id;
    }
}

void TransfersPanelState::closeWithoutToggle()
{
    if (!m_open || toggleShown())
        return;
    m_open = m_openForQuestion = false;
    listRows();
}

} // namespace duo::app
