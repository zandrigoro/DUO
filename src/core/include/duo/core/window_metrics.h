#pragma once

#include <QSize>

namespace duo::core {

// Smallest main window size (SPEC section 5, author decision 2026-12-05).
QSize minimumWindowSize();

// Size of the main window on first start (author decision 2026-12-06).
QSize defaultWindowSize();

// Smallest width of one pane (SPEC section 5).
int minimumPaneWidth();

} // namespace duo::core
