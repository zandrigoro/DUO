#include "system_drop.h"

namespace duo::app {

void installSystemDrop() {}

bool showSystemDropHint(const QMimeData &, core::DropEffect, const QString &)
{
    return false;
}

} // namespace duo::app
