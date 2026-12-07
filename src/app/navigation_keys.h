#pragma once

#include <QList>
#include <QString>
#include <Qt>

#include <optional>

class QKeyEvent;

namespace duo::app {

// What a navigation key does in a pane.
enum class NavigationAction {
    Back,
    Forward,
    Up,
    EditAddress,
    Refresh,
};

// A key on the keyboard by its position, as each OS reports it with a key event, so a
// shortcut works in every keyboard layout (Ctrl+L where that key types "д"). 0 = not used.
// Windows: the virtual key code (the same for a letter position in Latin and Cyrillic
// layouts); macOS: the kVK_ key code; Linux (xcb, Wayland): the XKB key code (evdev + 8).
struct PhysicalKey
{
    quint32 windowsVirtualKey = 0;
    quint32 macKeyCode = 0;
    quint32 xkbKeyCode = 0;
};

// One shortcut: the action, the modifiers, the Qt key, and for a letter its physical key.
// Keys that do not depend on the layout (arrows, Backspace) need no physical key.
struct KeyBinding
{
    NavigationAction action;
    Qt::KeyboardModifiers modifiers;
    Qt::Key key;
    PhysicalKey physical;
};

// The navigation shortcuts of a pane, in one table (the command catalog of C10 takes them
// over): Alt+Left back, Alt+Right forward, Backspace up, Ctrl+L edit the address, Ctrl+R and
// F5 refresh (task 015). An action may have several keys; the first is the one shown.
const QList<KeyBinding> &navigationKeyBindings();

// The action of a key press, by the table; nothing when the press is not one of them.
std::optional<NavigationAction> navigationActionFor(const QKeyEvent &event);

// The shortcut of an action as shown in a tooltip ("Alt+←", "Backspace", "Ctrl+L").
QString navigationShortcutText(NavigationAction action);

} // namespace duo::app
