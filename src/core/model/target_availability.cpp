#include "duo/core/model/target_availability.h"

namespace duo::core {

TargetAvailability TargetAvailability::available()
{
    return TargetAvailability();
}

TargetAvailability TargetAvailability::unavailable(UnavailableReason reason)
{
    TargetAvailability result;
    result.m_reason = reason;
    return result;
}

QList<RecoveryAction> TargetAvailability::actions() const
{
    if (isAvailable())
        return {};
    return {RecoveryAction::Retry, RecoveryAction::Find, RecoveryAction::Up};
}

} // namespace duo::core
