#pragma once

#include "duo/core/platform/platform_os.h"

#include <stdexcept>

namespace duo::core::platform {

// Thrown by every Platform member that has no implementation yet on this OS.
// The message ("<feature> is not implemented yet on <OS>") is a developer diagnostic,
// not UI text.
class NotImplementedError : public std::runtime_error
{
public:
    NotImplementedError(const QString &feature, PlatformOs os);

    const QString &feature() const { return m_feature; }
    PlatformOs os() const { return m_os; }

private:
    QString m_feature;
    PlatformOs m_os;
};

} // namespace duo::core::platform
