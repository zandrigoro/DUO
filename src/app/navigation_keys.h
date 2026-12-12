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
// layouts); macOS: the kVK_ key code (there 0 is the A key, so another value means "not used");
// Linux (xcb, Wayland): the XKB key code (evdev + 8).
struct PhysicalKey
{
    static constexpr quint32 kNoMacKey = 0xFFFF;

    quint32 windowsVirtualKey = 0;
    quint32 macKeyCode = kNoMacKey;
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
// over): Alt+Left back, Alt+Right forward, Backspace up, Ctrl+L edit the address, Ctrl+R
// refresh (task 015; F5 copies since task 020). An action may have several keys; the first is
// the one shown.
const QList<KeyBinding> &navigationKeyBindings();

// The action of a key press, by the table; nothing when the press is not one of them.
std::optional<NavigationAction> navigationActionFor(const QKeyEvent &event);

// The shortcut of an action as shown in a tooltip ("Alt+←", "Backspace", "Ctrl+L").
QString navigationShortcutText(NavigationAction action);

// What a tab key does in the active pane (task 016). They work wherever the keyboard focus is
// in the window.
enum class TabAction {
    NewTab,
    CloseTab,
    ReopenClosedTab,
    NextTab,
    PreviousTab,
    GoToTab1,
    GoToTab2,
    GoToTab3,
    GoToTab4,
    GoToTab5,
    GoToTab6,
    GoToTab7,
    GoToTab8,
    GoToLastTab, // Ctrl+9
};

struct TabKeyBinding
{
    TabAction action;
    Qt::KeyboardModifiers modifiers;
    Qt::Key key;
    PhysicalKey physical;
};

// The tab shortcuts, in the same table style: Ctrl+N new tab, Ctrl+W close, Ctrl+Shift+T
// reopen, Ctrl+Tab / Ctrl+Shift+Tab next / previous, Ctrl+1 ... Ctrl+8 that tab, Ctrl+9 the
// last one. Letters and digits by their physical key.
const QList<TabKeyBinding> &tabKeyBindings();
std::optional<TabAction> tabActionFor(const QKeyEvent &event);
// The shortcut of a tab action as shown in a menu ("Ctrl+W").
QString tabShortcutText(TabAction action);

// What a transfer key does (task 020): the selection of the active pane into the folder of the
// other pane. They work wherever the keyboard focus is in the window.
enum class TransferAction {
    CopyToOtherPane, // F5
    MoveToOtherPane, // F6
};

struct TransferKeyBinding
{
    TransferAction action;
    Qt::KeyboardModifiers modifiers;
    Qt::Key key;
};

const QList<TransferKeyBinding> &transferKeyBindings();
std::optional<TransferAction> transferActionFor(const QKeyEvent &event);

// Delete, rename, new folder (task 022), new file (tasks 027, 034), change the extension (task 034)
// in the active pane. Delete and rename work while the keyboard is in its list; the new ones
// wherever it is in the window.
enum class FileAction {
    Delete,          // Delete: to the Trash
    DeleteForGood,   // Shift+Delete
    Rename,          // F2: the name before the extension selected
    ChangeExtension, // Shift+F2: the extension selected
    NewFolder,       // F7, Ctrl+Shift+N
    NewFile,         // Shift+F7, Shift+F4: the name typed in the pane decides the type
};

struct FileKeyBinding
{
    FileAction action;
    Qt::KeyboardModifiers modifiers;
    Qt::Key key;
    PhysicalKey physical;
};

const QList<FileKeyBinding> &fileKeyBindings();
std::optional<FileAction> fileActionFor(const QKeyEvent &event);
// The name of the command, translated ("Видалити назавжди").
QString fileActionName(FileAction action);
// "F7"; the first key of the command (the one the Menu shows); empty for a command without a key.
QString fileShortcutText(FileAction action);
// The command creates something in the folder of the active pane.
bool createsItem(FileAction action);

// Undo and redo of the file actions (task 025), wherever the keyboard is in the window; in a text
// field they are the field's own.
enum class HistoryAction {
    Undo, // Ctrl+Z
    Redo, // Ctrl+Y, Ctrl+Shift+Z
};

struct HistoryKeyBinding
{
    HistoryAction action;
    Qt::KeyboardModifiers modifiers;
    Qt::Key key;
    PhysicalKey physical;
};

const QList<HistoryKeyBinding> &historyKeyBindings();
std::optional<HistoryAction> historyActionFor(const QKeyEvent &event);
// "Ctrl+Z"
QString historyShortcutText(HistoryAction action);

// The clipboard (task 026), for the active pane; in a text field copy, cut and paste are the
// field's own.
enum class ClipboardAction {
    Copy,     // Ctrl+C
    Cut,      // Ctrl+X
    Paste,    // Ctrl+V
    CopyPath, // Ctrl+Shift+C: the full path as text
};

struct ClipboardKeyBinding
{
    ClipboardAction action;
    Qt::KeyboardModifiers modifiers;
    Qt::Key key;
    PhysicalKey physical;
};

const QList<ClipboardKeyBinding> &clipboardKeyBindings();
std::optional<ClipboardAction> clipboardActionFor(const QKeyEvent &event);
// "Ctrl+C"
QString clipboardShortcutText(ClipboardAction action);

// The selection (task 023), in the list that has the keyboard.
enum class SelectionAction {
    Toggle, // Space: the focused item, then one row down
    All,    // Ctrl+A
    Invert, // Ctrl+Shift+A
    Clear,  // Esc
};

struct SelectionKeyBinding
{
    SelectionAction action;
    Qt::KeyboardModifiers modifiers;
    Qt::Key key;
    PhysicalKey physical;
};

const QList<SelectionKeyBinding> &selectionKeyBindings();
std::optional<SelectionAction> selectionActionFor(const QKeyEvent &event);

// The search of the active pane (task 035), wherever the keyboard is in the window.
enum class SearchAction {
    ToggleViewer,
    ShowSearch, // Ctrl+F: the search row of the active pane, the cursor in its field
};

struct SearchKeyBinding
{
    SearchAction action;
    Qt::KeyboardModifiers modifiers;
    Qt::Key key;
    PhysicalKey physical;
};

const QList<SearchKeyBinding> &searchKeyBindings();
std::optional<SearchAction> searchActionFor(const QKeyEvent &event);
// "Ctrl+F"
QString searchShortcutText(SearchAction action);

} // namespace duo::app
