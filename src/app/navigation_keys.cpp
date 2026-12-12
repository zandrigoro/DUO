#include "navigation_keys.h"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QKeySequence>

#include "duo/core/platform/platform_os.h"

namespace duo::app {

const QList<KeyBinding> &navigationKeyBindings()
{
    // L: Windows VK_L 0x4C, macOS kVK_ANSI_L 0x25, XKB 46 (evdev KEY_L 38 + 8).
    // R: Windows VK_R 0x52, macOS kVK_ANSI_R 0x0F, XKB 27 (evdev KEY_R 19 + 8).
    static const QList<KeyBinding> bindings{
        {NavigationAction::Back, Qt::AltModifier, Qt::Key_Left, {}},
        {NavigationAction::Forward, Qt::AltModifier, Qt::Key_Right, {}},
        {NavigationAction::Up, Qt::NoModifier, Qt::Key_Backspace, {}},
        {NavigationAction::EditAddress, Qt::ControlModifier, Qt::Key_L, {0x4C, 0x25, 46}},
        {NavigationAction::Refresh, Qt::ControlModifier, Qt::Key_R, {0x52, 0x0F, 27}},
    };
    return bindings;
}

namespace {

bool samePhysicalKey(const PhysicalKey &physical, const QKeyEvent &event)
{
    using core::platform::PlatformOs;
    switch (core::platform::currentOs()) {
    case PlatformOs::Windows:
        return physical.windowsVirtualKey != 0
               && event.nativeVirtualKey() == physical.windowsVirtualKey;
    case PlatformOs::MacOS:
        // The A key has the code 0, which an event without native codes has too: for it the
        // letter must be one of another alphabet (a Latin letter is found by its Qt key).
        if (physical.macKeyCode == 0 && (event.key() <= 0xFF || event.key() >= Qt::Key_Escape))
            return false;
        return physical.macKeyCode != PhysicalKey::kNoMacKey
               && event.nativeVirtualKey() == physical.macKeyCode;
    case PlatformOs::Linux:
        return physical.xkbKeyCode != 0 && event.nativeScanCode() == physical.xkbKeyCode;
    }
    return false;
}

} // namespace

std::optional<NavigationAction> navigationActionFor(const QKeyEvent &event)
{
    const Qt::KeyboardModifiers modifiers = event.modifiers() & ~Qt::KeypadModifier;
    for (const KeyBinding &binding : navigationKeyBindings()) {
        if (modifiers != binding.modifiers)
            continue;
        if (event.key() == binding.key || samePhysicalKey(binding.physical, event))
            return binding.action;
    }
    return std::nullopt;
}

QString navigationShortcutText(NavigationAction action)
{
    for (const KeyBinding &binding : navigationKeyBindings()) {
        if (binding.action != action)
            continue;
        QString text = QKeySequence(binding.modifiers | binding.key).toString(QKeySequence::NativeText);
        // Arrow keys as arrows ("Alt+Left" -> "Alt+←").
        const QString keyName = QKeySequence(binding.key).toString(QKeySequence::NativeText);
        QString arrow;
        if (binding.key == Qt::Key_Left)
            arrow = QStringLiteral("←");
        else if (binding.key == Qt::Key_Right)
            arrow = QStringLiteral("→");
        if (!arrow.isEmpty() && text.endsWith(keyName))
            text = text.left(text.size() - keyName.size()) + arrow;
        return text;
    }
    return {};
}

const QList<TabKeyBinding> &tabKeyBindings()
{
    // N: Windows VK_N 0x4E, macOS kVK_ANSI_N 0x2D, XKB 57 (evdev KEY_N 49 + 8).
    // W: Windows VK_W 0x57, macOS kVK_ANSI_W 0x0D, XKB 25 (evdev KEY_W 17 + 8).
    // T: Windows VK_T 0x54, macOS kVK_ANSI_T 0x11, XKB 28 (evdev KEY_T 20 + 8).
    // Digits 1-9: Windows VK 0x31-0x39; macOS kVK_ANSI_1 ... kVK_ANSI_9; XKB 10-18.
    const Qt::KeyboardModifiers ctrl = Qt::ControlModifier;
    const Qt::KeyboardModifiers ctrlShift = Qt::ControlModifier | Qt::ShiftModifier;
    static const QList<TabKeyBinding> bindings{
        {TabAction::NewTab, ctrl, Qt::Key_N, {0x4E, 0x2D, 57}},
        {TabAction::CloseTab, ctrl, Qt::Key_W, {0x57, 0x0D, 25}},
        {TabAction::ReopenClosedTab, ctrlShift, Qt::Key_T, {0x54, 0x11, 28}},
        {TabAction::NextTab, ctrl, Qt::Key_Tab, {}},
        {TabAction::PreviousTab, ctrlShift, Qt::Key_Backtab, {}},
        {TabAction::PreviousTab, ctrlShift, Qt::Key_Tab, {}},
        {TabAction::GoToTab1, ctrl, Qt::Key_1, {0x31, 0x12, 10}},
        {TabAction::GoToTab2, ctrl, Qt::Key_2, {0x32, 0x13, 11}},
        {TabAction::GoToTab3, ctrl, Qt::Key_3, {0x33, 0x14, 12}},
        {TabAction::GoToTab4, ctrl, Qt::Key_4, {0x34, 0x15, 13}},
        {TabAction::GoToTab5, ctrl, Qt::Key_5, {0x35, 0x17, 14}},
        {TabAction::GoToTab6, ctrl, Qt::Key_6, {0x36, 0x16, 15}},
        {TabAction::GoToTab7, ctrl, Qt::Key_7, {0x37, 0x1A, 16}},
        {TabAction::GoToTab8, ctrl, Qt::Key_8, {0x38, 0x1C, 17}},
        {TabAction::GoToLastTab, ctrl, Qt::Key_9, {0x39, 0x19, 18}},
    };
    return bindings;
}

const QList<TransferKeyBinding> &transferKeyBindings()
{
    // Function keys do not depend on the layout: no physical key needed.
    static const QList<TransferKeyBinding> bindings{
        {TransferAction::CopyToOtherPane, Qt::NoModifier, Qt::Key_F5},
        {TransferAction::MoveToOtherPane, Qt::NoModifier, Qt::Key_F6},
    };
    return bindings;
}

std::optional<TransferAction> transferActionFor(const QKeyEvent &event)
{
    const Qt::KeyboardModifiers modifiers = event.modifiers() & ~Qt::KeypadModifier;
    for (const TransferKeyBinding &binding : transferKeyBindings()) {
        if (modifiers == binding.modifiers && event.key() == binding.key)
            return binding.action;
    }
    return std::nullopt;
}

std::optional<TabAction> tabActionFor(const QKeyEvent &event)
{
    const Qt::KeyboardModifiers modifiers = event.modifiers() & ~Qt::KeypadModifier;
    for (const TabKeyBinding &binding : tabKeyBindings()) {
        if (modifiers != binding.modifiers)
            continue;
        if (event.key() == binding.key || samePhysicalKey(binding.physical, event))
            return binding.action;
    }
    return std::nullopt;
}

QString tabShortcutText(TabAction action)
{
    for (const TabKeyBinding &binding : tabKeyBindings()) {
        if (binding.action == action)
            return QKeySequence(binding.modifiers | binding.key).toString(QKeySequence::NativeText);
    }
    return {};
}

const QList<FileKeyBinding> &fileKeyBindings()
{
    // N: see tabKeyBindings(). The other keys do not depend on the layout.
    static const QList<FileKeyBinding> bindings{
        {FileAction::Delete, Qt::NoModifier, Qt::Key_Delete, {}},
        {FileAction::DeleteForGood, Qt::ShiftModifier, Qt::Key_Delete, {}},
        {FileAction::Rename, Qt::NoModifier, Qt::Key_F2, {}},
        {FileAction::ChangeExtension, Qt::ShiftModifier, Qt::Key_F2, {}},
        {FileAction::NewFolder, Qt::NoModifier, Qt::Key_F7, {}},
        {FileAction::NewFolder, Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_N, {0x4E, 0x2D, 57}},
        // Shift+F7 pairs with F7 and is the one the Menu shows; Shift+F4 for Total Commander users.
        {FileAction::NewFile, Qt::ShiftModifier, Qt::Key_F7, {}},
        {FileAction::NewFile, Qt::ShiftModifier, Qt::Key_F4, {}},
    };
    return bindings;
}

std::optional<FileAction> fileActionFor(const QKeyEvent &event)
{
    const Qt::KeyboardModifiers modifiers = event.modifiers() & ~Qt::KeypadModifier;
    for (const FileKeyBinding &binding : fileKeyBindings()) {
        if (modifiers != binding.modifiers)
            continue;
        if (event.key() == binding.key || samePhysicalKey(binding.physical, event))
            return binding.action;
    }
    return std::nullopt;
}

const QList<HistoryKeyBinding> &historyKeyBindings()
{
    // Z: Windows VK_Z 0x5A, macOS kVK_ANSI_Z 0x06, XKB 52 (evdev KEY_Z 44 + 8).
    // Y: Windows VK_Y 0x59, macOS kVK_ANSI_Y 0x10, XKB 29 (evdev KEY_Y 21 + 8).
    static const QList<HistoryKeyBinding> bindings{
        {HistoryAction::Undo, Qt::ControlModifier, Qt::Key_Z, {0x5A, 0x06, 52}},
        {HistoryAction::Redo, Qt::ControlModifier, Qt::Key_Y, {0x59, 0x10, 29}},
        {HistoryAction::Redo, Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_Z, {0x5A, 0x06, 52}},
    };
    return bindings;
}

std::optional<HistoryAction> historyActionFor(const QKeyEvent &event)
{
    const Qt::KeyboardModifiers modifiers = event.modifiers() & ~Qt::KeypadModifier;
    // The letter first: on a German keyboard Z and Y have changed places.
    for (const bool byLetter : {true, false}) {
        for (const HistoryKeyBinding &binding : historyKeyBindings()) {
            if (modifiers == binding.modifiers
                && (byLetter ? event.key() == binding.key : samePhysicalKey(binding.physical, event)))
                return binding.action;
        }
    }
    return std::nullopt;
}

QString historyShortcutText(HistoryAction action)
{
    for (const HistoryKeyBinding &binding : historyKeyBindings()) {
        if (binding.action == action)
            return QKeySequence(binding.modifiers | binding.key).toString(QKeySequence::NativeText);
    }
    return {};
}

const QList<ClipboardKeyBinding> &clipboardKeyBindings()
{
    // C: Windows VK_C 0x43, macOS kVK_ANSI_C 0x08, XKB 54 (evdev KEY_C 46 + 8).
    // X: Windows VK_X 0x58, macOS kVK_ANSI_X 0x07, XKB 53 (evdev KEY_X 45 + 8).
    // V: Windows VK_V 0x56, macOS kVK_ANSI_V 0x09, XKB 55 (evdev KEY_V 47 + 8).
    static const QList<ClipboardKeyBinding> bindings{
        {ClipboardAction::Copy, Qt::ControlModifier, Qt::Key_C, {0x43, 0x08, 54}},
        {ClipboardAction::Cut, Qt::ControlModifier, Qt::Key_X, {0x58, 0x07, 53}},
        {ClipboardAction::Paste, Qt::ControlModifier, Qt::Key_V, {0x56, 0x09, 55}},
        {ClipboardAction::CopyPath, Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_C, {0x43, 0x08, 54}},
    };
    return bindings;
}

std::optional<ClipboardAction> clipboardActionFor(const QKeyEvent &event)
{
    const Qt::KeyboardModifiers modifiers = event.modifiers() & ~Qt::KeypadModifier;
    // The letter first: in some Latin layouts (Dvorak) the letters have other places.
    for (const bool byLetter : {true, false}) {
        for (const ClipboardKeyBinding &binding : clipboardKeyBindings()) {
            if (modifiers == binding.modifiers
                && (byLetter ? event.key() == binding.key : samePhysicalKey(binding.physical, event)))
                return binding.action;
        }
    }
    return std::nullopt;
}

QString clipboardShortcutText(ClipboardAction action)
{
    for (const ClipboardKeyBinding &binding : clipboardKeyBindings()) {
        if (binding.action == action)
            return QKeySequence(binding.modifiers | binding.key).toString(QKeySequence::NativeText);
    }
    return {};
}

const QList<SelectionKeyBinding> &selectionKeyBindings()
{
    // A: Windows VK_A 0x41, macOS kVK_ANSI_A 0x00, XKB 38 (evdev KEY_A 30 + 8).
    static const QList<SelectionKeyBinding> bindings{
        {SelectionAction::Toggle, Qt::NoModifier, Qt::Key_Space, {}},
        {SelectionAction::All, Qt::ControlModifier, Qt::Key_A, {0x41, 0x00, 38}},
        {SelectionAction::Invert, Qt::ControlModifier | Qt::ShiftModifier, Qt::Key_A, {0x41, 0x00, 38}},
        {SelectionAction::Clear, Qt::NoModifier, Qt::Key_Escape, {}},
    };
    return bindings;
}

std::optional<SelectionAction> selectionActionFor(const QKeyEvent &event)
{
    const Qt::KeyboardModifiers modifiers = event.modifiers() & ~Qt::KeypadModifier;
    for (const SelectionKeyBinding &binding : selectionKeyBindings()) {
        if (modifiers != binding.modifiers)
            continue;
        if (event.key() == binding.key || samePhysicalKey(binding.physical, event))
            return binding.action;
    }
    return std::nullopt;
}

const QList<SearchKeyBinding> &searchKeyBindings()
{
    // F: Windows VK_F 0x46, macOS kVK_ANSI_F 0x03, XKB 41 (evdev KEY_F 33 + 8).
    static const QList<SearchKeyBinding> bindings{
        {SearchAction::ToggleViewer, Qt::NoModifier, Qt::Key_F3, {}},
        {SearchAction::ShowSearch, Qt::ControlModifier, Qt::Key_F, {0x46, 0x03, 41}},
    };
    return bindings;
}

std::optional<SearchAction> searchActionFor(const QKeyEvent &event)
{
    const Qt::KeyboardModifiers modifiers = event.modifiers() & ~Qt::KeypadModifier;
    for (const SearchKeyBinding &binding : searchKeyBindings()) {
        if (modifiers != binding.modifiers)
            continue;
        if (event.key() == binding.key || samePhysicalKey(binding.physical, event))
            return binding.action;
    }
    return std::nullopt;
}

QString searchShortcutText(SearchAction action)
{
    for (const SearchKeyBinding &binding : searchKeyBindings()) {
        if (binding.action == action)
            return QKeySequence(binding.modifiers | binding.key).toString(QKeySequence::NativeText);
    }
    return {};
}

QString fileActionName(FileAction action)
{
    switch (action) {
    case FileAction::Delete:
        return QCoreApplication::translate("duo::app::FileAction", "Delete");
    case FileAction::DeleteForGood:
        return QCoreApplication::translate("duo::app::FileAction", "Delete for good");
    case FileAction::Rename:
        return QCoreApplication::translate("duo::app::FileAction", "Rename");
    case FileAction::ChangeExtension:
        return QCoreApplication::translate("duo::app::FileAction", "Change extension");
    case FileAction::NewFolder:
        return QCoreApplication::translate("duo::app::FileAction", "Create a folder");
    case FileAction::NewFile:
        return QCoreApplication::translate("duo::app::FileAction", "Create a file");
    }
    return {};
}

QString fileShortcutText(FileAction action)
{
    for (const FileKeyBinding &binding : fileKeyBindings()) {
        if (binding.action == action)
            return QKeySequence(binding.modifiers | binding.key).toString(QKeySequence::NativeText);
    }
    return {};
}

bool createsItem(FileAction action)
{
    return action == FileAction::NewFolder || action == FileAction::NewFile;
}

} // namespace duo::app
