#pragma once

class QWidget;

namespace duo::app {

// Resize frame timing hook, used only by tools/resize-probe.
// When the environment variable DUO_RESIZE_PROBE holds a file path, the app appends one line
// per resize frame of the main window to that file:
//   frame <wall clock, microseconds since 1970-01-01 UTC> <width> <frame ms> <resize ms> <paint ms>
// where "frame ms" runs from the start of handling a resize of the window until the end of
// handling the paint that follows it (all widgets laid out and painted for the new size),
// "resize ms" and "paint ms" are the handling times of the two steps.
// Without the variable it does nothing.
void installResizeProbe(QWidget &window);

} // namespace duo::app
