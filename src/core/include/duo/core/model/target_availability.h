#pragma once

#include <QList>

#include <optional>

namespace duo::core {

// Why a target cannot be shown right now.
enum class UnavailableReason {
    NotFound,
    AccessDenied,
    DeviceNotReady,
    Offline,
    IoError,
};

// What the user can do about an unavailable target. Data only: the window decides how to show it.
enum class RecoveryAction {
    Retry,
    Find,
    Up,
};

// Whether a tab's target can be shown. An unavailable target never destroys the tab.
class TargetAvailability
{
public:
    static TargetAvailability available();
    static TargetAvailability unavailable(UnavailableReason reason);

    bool isAvailable() const { return !m_reason.has_value(); }

    // Set only when unavailable.
    std::optional<UnavailableReason> reason() const { return m_reason; }

    // Retry, Find, Up when unavailable; empty when available.
    QList<RecoveryAction> actions() const;

private:
    TargetAvailability() = default;

    std::optional<UnavailableReason> m_reason;
};

} // namespace duo::core
