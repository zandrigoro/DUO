#pragma once

class QWidget;

namespace duo::app {

// Startup measurement hook, used only by tools/startup-probe.
// When the environment variable DUO_STARTUP_PROBE holds a file path, the app writes
// the wall clock time (microseconds since 1970-01-01 UTC) right after the first
// paint of the main window has been handled, then quits. Without the variable it
// does nothing.
void installStartupProbe(QWidget& window);

} // namespace duo::app
