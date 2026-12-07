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

bool TabHistory::goBack(qsizetype steps)
{
    if (steps < 1 || steps > m_index)
        return false;
    m_index -= steps;
    return true;
}

std::vector<Target> TabHistory::backTargets() const
{
    std::vector<Target> targets;
    targets.reserve(static_cast<std::size_t>(m_index));
    for (qsizetype i = m_index - 1; i >= 0; --i)
        targets.push_back(m_entries[static_cast<std::size_t>(i)]);
    return targets;
}

bool TabHistory::goForward()
{
    if (!canGoForward())
        return false;
    ++m_index;
    return true;
}

} // namespace duo::core
