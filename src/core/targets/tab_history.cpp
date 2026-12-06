#include "duo/core/targets/tab_history.h"

#include "duo/core/targets/target_comparer.h"

namespace duo::core {

TabHistory::TabHistory(Target current)
{
    m_entries.push_back(std::move(current));
}

bool TabHistory::navigate(const Target &target)
{
    if (TargetComparer::standard().equals(current(), target))
        return false;
    m_entries.erase(m_entries.begin() + m_index + 1, m_entries.end());
    m_entries.push_back(target);
    ++m_index;
    return true;
}

bool TabHistory::goBack()
{
    if (!canGoBack())
        return false;
    --m_index;
    return true;
}

bool TabHistory::goForward()
{
    if (!canGoForward())
        return false;
    ++m_index;
    return true;
}

} // namespace duo::core
