#pragma once

#include "duo/core/model/target.h"
#include "duo/core/model/target_availability.h"
#include "duo/core/model/view_state.h"
#include "duo/core/targets/tab_history.h"

#include <QUuid>

namespace duo::core {

enum class NavigationResult {
    Navigated,
    SameTarget,       // already showing it: nothing changes
    RejectedExternal, // file, application, URL are launched, not shown in a tab
};

// A tab = target + view state. Availability and history live in memory only (not in JSON).
class Tab
{
public:
    explicit Tab(Target target, ViewState view = {}, QUuid id = QUuid::createUuid());

    QUuid id() const { return m_id; }
    // A copy with its own new id: the same target, history, view state and availability.
    // The copy and the original are independent from then on.
    Tab duplicated() const;
    const Target &target() const { return m_history.current(); }

    const ViewState &view() const { return m_view; }
    void setView(ViewState view) { m_view = std::move(view); }

    const TargetAvailability &availability() const { return m_availability; }
    const TabHistory &history() const { return m_history; }

    // Shows another target in this tab. The view state is kept. A new target starts as available.
    NavigationResult navigate(const Target &target);
    bool goBack(qsizetype steps = 1);
    bool goForward();

    // A folder was renamed: this tab and its history follow it (no history entry).
    bool renameFolder(const QString &from, const QString &to) { return m_history.renameFolder(from, to); }

    // The target stays and the view state is not touched; only the mark changes.
    void markUnavailable(UnavailableReason reason);
    void markAvailable();

private:
    QUuid m_id;
    ViewState m_view;
    TabHistory m_history;
    TargetAvailability m_availability = TargetAvailability::available();
};

} // namespace duo::core
