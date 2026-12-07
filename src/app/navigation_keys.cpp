#include "navigation_keys.h"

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
        {NavigationAction::Refresh, Qt::NoModifier, Qt::Key_F5, {}},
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
        return physical.macKeyCode != 0 && event.nativeVirtualKey() == physical.macKeyCode;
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

} // namespace duo::app
