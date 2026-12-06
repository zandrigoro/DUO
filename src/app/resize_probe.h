#pragma once

#include <memory>

class QApplication;
class QWidget;

namespace duo::app {

// Resize frame timing hook, used only by tools/resize-probe.
// When the environment variable DUO_RESIZE_PROBE holds a file path, the app appends one line
// per resize frame of the main window to that file:
//   frame <wall clock, microseconds since 1970-01-01 UTC> <width> <frame ms> <resize ms>
//         <paint ms> <part>=<ms> ...
// where "frame ms" runs from the start of handling a resize of the window until the end of
// handling the paint that follows it (all widgets laid out and painted for the new size),
// "resize ms" and "paint ms" are the handling times of the two steps, and the parts split the
// frame by the events Qt delivers inside it (each event's own time, without the events it
// sends in turn; names in resize_probe.cpp, kPartNames).
// Without the variable it does nothing.

// The application object: with DUO_RESIZE_PROBE set, a QApplication that times the events it
// delivers during a resize frame; otherwise a plain QApplication.
std::unique_ptr<QApplication> createApplication(int &argc, char **argv);

// Starts the frame lines for this window (call after createApplication, before show).
void installResizeProbe(QWidget &window);

} // namespace duo::app
