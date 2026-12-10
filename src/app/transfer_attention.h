#pragma once

#include "duo/core/transfers/transfer_types.h"

namespace duo::app {

// A question waits for the user: the task has a card.
inline bool transferNeedsDecision(const core::TransferTaskInfo &task)
{
    return task.question.has_value() && task.question->asks();
}

} // namespace duo::app
