#include "system_drop.h"

namespace duo::app {

SystemDrop::SystemDrop() = default;
SystemDrop::~SystemDrop() = default;

bool showSystemDropHint(const QMimeData &, core::DropEffect, const QString &)
{
    return false;
}

} // namespace duo::app
