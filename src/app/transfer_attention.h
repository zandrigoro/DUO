#pragma once

#include "duo/core/transfers/transfer_types.h"

namespace duo::app {

// What of a transfer task the window must show (020-fix-5).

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

// Ended well, so the list does not show it (the status bar block shows the result, and its
// "Подробиці" bring the row back): done without failures (every object skipped too), or
// cancelled before anything was published.
inline bool transferLeavesList(const core::TransferTaskInfo &task)
{
    if (!task.failures.isEmpty())
        return false;
    return task.state == core::TransferState::Done
           || (task.state == core::TransferState::Cancelled && task.copiedFiles == 0);
}

} // namespace duo::app
