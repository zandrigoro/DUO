#pragma once

#include <Qt>

namespace duo::app {

// Where a click on a folder (list, tree, address segment, drop-down item) opens it.
enum class OpenIn {
    CurrentTab,    // a plain click ("navigation always in the current tab")
    NewTabBehind,  // Ctrl+click, middle click: a new tab, the current one stays active
    NewTabInFront, // Ctrl+Shift+click, Shift+middle click: a new active tab
};

// The rule for a click with `button` and `modifiers`. Other buttons: CurrentTab.
inline OpenIn openInFor(Qt::MouseButton button, Qt::KeyboardModifiers modifiers)
{
    const bool shift = modifiers & Qt::ShiftModifier;
    if (button == Qt::MiddleButton)
        return shift ? OpenIn::NewTabInFront : OpenIn::NewTabBehind;
    if (button == Qt::LeftButton && (modifiers & Qt::ControlModifier))
        return shift ? OpenIn::NewTabInFront : OpenIn::NewTabBehind;
    return OpenIn::CurrentTab;
}

} // namespace duo::app
