#pragma once

#include "duo/core/model/target.h"

#include <QtGlobal>

#include <vector>

namespace duo::core {

// Back/forward history of one tab's targets. Memory only.
class TabHistory
{
public:
    explicit TabHistory(Target current);

    const Target &current() const { return m_entries[static_cast<std::size_t>(m_index)]; }

    bool canGoBack() const { return m_index > 0; }
    bool canGoForward() const { return m_index + 1 < static_cast<qsizetype>(m_entries.size()); }
    qsizetype backCount() const { return m_index; }
    qsizetype forwardCount() const { return static_cast<qsizetype>(m_entries.size()) - m_index - 1; }

    // Adds a target after the current one and drops the forward entries.
    // Returns false and changes nothing if it is the same target (TargetComparer::standard()).
    bool navigate(const Target &target);

    // Moves `steps` entries back (1 = the previous place). Returns false and changes nothing
    // when there are fewer entries than that (or steps < 1).
    bool goBack(qsizetype steps = 1);
    bool goForward();

    // The places before the current one, newest first (the first is where goBack() leads).
    std::vector<Target> backTargets() const;

    // A folder was renamed: the entries at or inside `from` (folders, searches) follow it.
    // False when there is none.
    bool renameFolder(const QString &from, const QString &to);

private:
    std::vector<Target> m_entries;
    qsizetype m_index = 0;
};

} // namespace duo::core
