#pragma once

#include "duo/core/model/workspace.h"

namespace duo::app {

// The workspace the window starts with (in memory, not saved):
// left pane shows the home folder, right pane the temporary folder.
core::Workspace createStartWorkspace();

} // namespace duo::app
