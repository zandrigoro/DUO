#include "duo/core/model/tab.h"

namespace duo::core {

Tab::Tab(Target target, ViewState view, QUuid id)
    : m_id(id), m_view(std::move(view)), m_history(std::move(target))
{
}

Tab Tab::duplicated() const
{
    Tab copy(*this);
    copy.m_id = QUuid::createUuid();
    return copy;
}

NavigationResult Tab::navigate(const Target &target)
{
    if (target.isExternal())
        return NavigationResult::RejectedExternal;
    if (!m_history.navigate(target))
        return NavigationResult::SameTarget;
    // The old mark belonged to the old target; the new one is read again by the pane.
    m_availability = TargetAvailability::available();
    return NavigationResult::Navigated;
}

bool Tab::goBack(qsizetype steps)
{
    if (!m_history.goBack(steps))
        return false;
    m_availability = TargetAvailability::available();
    return true;
}

bool Tab::goForward()
{
    if (!m_history.goForward())
        return false;
    m_availability = TargetAvailability::available();
    return true;
}

void Tab::markUnavailable(UnavailableReason reason)
{
    m_availability = TargetAvailability::unavailable(reason);
}

void Tab::markAvailable()
{
    m_availability = TargetAvailability::available();
}

} // namespace duo::core
