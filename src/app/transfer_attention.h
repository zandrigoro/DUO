#pragma once

#include "duo/core/transfers/transfer_types.h"

namespace duo::app {

// What of a transfer task the window must show (020-fix-5, task 021).

// A question waits for the user.
inline bool transferNeedsDecision(const core::TransferTaskInfo &task)
{
    return task.question.has_value() && !task.question->files.isEmpty();
}

// The task did not start, or some of its objects failed.
inline bool transferHasProblem(const core::TransferTaskInfo &task)
{
    return task.state == core::TransferState::Failed
           || (core::isFinishedTransferState(task.state) && !task.failures.isEmpty());
}

// The list has a row for it: every task, except one cancelled before anything was done.
inline bool transferIsListed(const core::TransferTaskInfo &task)
{
    return task.state != core::TransferState::Cancelled || !task.failures.isEmpty() || task.doneObjects() > 0;
}

} // namespace duo::app
