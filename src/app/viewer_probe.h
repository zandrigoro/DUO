#pragma once

namespace duo::core {
class PaneList;
class WindowLayoutState;
}

namespace duo::app {
class MainWindow;

// DUO_VIEWER_PROBE names a directory with the fixtures described in reports/037.md.
// DUO_VIEWER_SCREEN names the laptop screen. Without both, no probe runs.
void installViewerProbe(MainWindow &window, core::PaneList &list, core::WindowLayoutState &state);
} // namespace duo::app
