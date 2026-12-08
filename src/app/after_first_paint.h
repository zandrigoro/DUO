#pragma once

#include <functional>

class QWidget;

namespace duo::app {

// Runs `run` once, after the first paint of `window` has been handled (queued behind it), so
// work that the first window does not need (reading the history journal, task 018) never
// delays it.
void runAfterFirstPaint(QWidget &window, std::function<void()> run);

} // namespace duo::app
