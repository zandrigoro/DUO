#pragma once

class QMouseEvent;

namespace duo::app {

// Qt sends the mouse press that closed a popup (a press outside it) again to the widget under
// the mouse, so one click would both close the popup and act there (switch a tab, select a
// row). Qt::WA_NoMouseReplay does not stop this in Qt 6.12 (measured with click-probe).
// Call this from the popup's mousePressEvent for a press outside it: the replay of that press
// (the same time stamp) and its release are dropped, so the click only closes the popup.
void dropReplayOf(const QMouseEvent &press);

} // namespace duo::app
