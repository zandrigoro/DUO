// Tasks 022, 023, 025, 026: the keys of delete, rename, new folder, the selection, undo, redo and the
// clipboard, also in the Ukrainian layout.

#include <QKeyEvent>
#include <QKeySequence>
#include <QTest>

#include "navigation_keys.h"
#include "test_support.h"

using namespace duo::app;

namespace {

// A key press as this OS reports it: the Qt key and text of the layout, and the native codes
// of the key's position.
QKeyEvent press(int key, Qt::KeyboardModifiers modifiers, const PhysicalKey &at = {}, const QString &text = {})
{
    const quint32 scanCode = duo::tests::isLinux() ? at.xkbKeyCode : 0;
    const quint32 virtualKey = duo::tests::isWindows() ? at.windowsVirtualKey
                               : duo::tests::isMacOS() ? at.macKeyCode
                                                       : 0;
    return QKeyEvent(QEvent::KeyPress, key, modifiers, scanCode, virtualKey, 0, text);
}

constexpr int kCyrillicTe = 0x0422; // "Т": what the N key types in the Ukrainian layout
const PhysicalKey kN{0x4E, 0x2D, 57};
constexpr int kCyrillicEf = 0x0424; // "Ф": the A key
const PhysicalKey kA{0x41, 0x00, 38};
constexpr int kCyrillicYa = 0x042F; // "Я": the Z key
const PhysicalKey kZ{0x5A, 0x06, 52};
constexpr int kCyrillicEn = 0x041D; // "Н": the Y key
const PhysicalKey kY{0x59, 0x10, 29};

} // namespace

class TestFileKeys : public QObject
{
    Q_OBJECT

private slots:
    void keys()
    {
        const Qt::KeyboardModifiers ctrlShift = Qt::ControlModifier | Qt::ShiftModifier;
        QCOMPARE(fileActionFor(press(Qt::Key_Delete, Qt::NoModifier)), FileAction::Delete);
        QCOMPARE(fileActionFor(press(Qt::Key_Delete, Qt::KeypadModifier)), FileAction::Delete);
        QCOMPARE(fileActionFor(press(Qt::Key_Delete, Qt::ShiftModifier)), FileAction::DeleteForGood);
        QCOMPARE(fileActionFor(press(Qt::Key_F2, Qt::NoModifier)), FileAction::Rename);
        QCOMPARE(fileActionFor(press(Qt::Key_F7, Qt::NoModifier)), FileAction::NewFolder);
        QCOMPARE(fileActionFor(press(Qt::Key_N, ctrlShift, kN)), FileAction::NewFolder);
        // Task 034: Shift+F7 (shown in the Menu) and Shift+F4 make a new file; Shift+F2 changes the extension.
        QCOMPARE(fileActionFor(press(Qt::Key_F7, Qt::ShiftModifier)), FileAction::NewFile);
        QCOMPARE(fileActionFor(press(Qt::Key_F4, Qt::ShiftModifier)), FileAction::NewFile);
        QCOMPARE(fileActionFor(press(Qt::Key_F2, Qt::ShiftModifier)), FileAction::ChangeExtension);
        QCOMPARE(fileShortcutText(FileAction::NewFolder), QKeySequence(Qt::Key_F7).toString(QKeySequence::NativeText));
        QCOMPARE(fileShortcutText(FileAction::NewFile),
                 QKeySequence(Qt::ShiftModifier | Qt::Key_F7).toString(QKeySequence::NativeText));
        QCOMPARE(fileShortcutText(FileAction::ChangeExtension),
                 QKeySequence(Qt::ShiftModifier | Qt::Key_F2).toString(QKeySequence::NativeText));
        // Other modifiers are other commands.
        QVERIFY(!fileActionFor(press(Qt::Key_Delete, Qt::ControlModifier)));
        QVERIFY(!fileActionFor(press(Qt::Key_F2, Qt::ControlModifier)));
        QVERIFY(!fileActionFor(press(Qt::Key_F7, Qt::ControlModifier)));
        QVERIFY(!fileActionFor(press(Qt::Key_F4, Qt::NoModifier)));
        QVERIFY(!fileActionFor(press(Qt::Key_F4, Qt::AltModifier)));
        QVERIFY(!fileActionFor(press(Qt::Key_N, Qt::ControlModifier, kN)));
        QVERIFY(!fileActionFor(press(Qt::Key_Backspace, Qt::NoModifier)));
    }

    // The Ukrainian layout: the N key types "т"; Qt reports that letter, the position is N's.
    void ukrainianLayout()
    {
        const Qt::KeyboardModifiers ctrlShift = Qt::ControlModifier | Qt::ShiftModifier;
        QCOMPARE(fileActionFor(press(kCyrillicTe, ctrlShift, kN, QStringLiteral("Т"))), FileAction::NewFolder);
        // Ctrl+N stays the new tab, and "т" typed as text is nothing.
        QCOMPARE(tabActionFor(press(kCyrillicTe, Qt::ControlModifier, kN)), TabAction::NewTab);
        QVERIFY(!tabActionFor(press(kCyrillicTe, ctrlShift, kN)));
        QVERIFY(!fileActionFor(press(kCyrillicTe, Qt::NoModifier, kN, QStringLiteral("т"))));
        // Another key with Ctrl+Shift (T reopens a tab) is not a new folder.
        QVERIFY(!fileActionFor(press(0x0415, ctrlShift, {0x54, 0x11, 28})));
    }

    void selectionKeys()
    {
        const Qt::KeyboardModifiers ctrlShift = Qt::ControlModifier | Qt::ShiftModifier;
        QCOMPARE(selectionActionFor(press(Qt::Key_Space, Qt::NoModifier)), SelectionAction::Toggle);
        QCOMPARE(selectionActionFor(press(Qt::Key_Escape, Qt::NoModifier)), SelectionAction::Clear);
        QCOMPARE(selectionActionFor(press(Qt::Key_A, Qt::ControlModifier, kA)), SelectionAction::All);
        QCOMPARE(selectionActionFor(press(Qt::Key_A, ctrlShift, kA)), SelectionAction::Invert);
        QCOMPARE(selectionActionFor(press(kCyrillicEf, Qt::ControlModifier, kA)), SelectionAction::All);
        QCOMPARE(selectionActionFor(press(kCyrillicEf, ctrlShift, kA)), SelectionAction::Invert);
        // Typed as text, and other keys (on macOS the A key has the code 0, as no code has).
        QVERIFY(!selectionActionFor(press(Qt::Key_A, Qt::NoModifier, kA, QStringLiteral("a"))));
        QVERIFY(!selectionActionFor(press(kCyrillicEf, Qt::NoModifier, kA, QStringLiteral("ф"))));
        QVERIFY(!selectionActionFor(press(kCyrillicTe, ctrlShift, kN)));
        QVERIFY(!selectionActionFor(QKeyEvent(QEvent::KeyPress, Qt::Key_Down, Qt::ControlModifier)));
        QVERIFY(!selectionActionFor(QKeyEvent(QEvent::KeyPress, Qt::Key_B, Qt::ControlModifier)));
        for (const SelectionKeyBinding &binding : selectionKeyBindings()) {
            const QKeyEvent event = press(binding.key, binding.modifiers, binding.physical);
            QCOMPARE(selectionActionFor(event), binding.action);
            QVERIFY(!tabActionFor(event));
            QVERIFY(!transferActionFor(event));
            QVERIFY(!navigationActionFor(event));
            QVERIFY(!fileActionFor(event));
        }
    }

    void historyKeys()
    {
        const Qt::KeyboardModifiers ctrlShift = Qt::ControlModifier | Qt::ShiftModifier;
        QCOMPARE(historyActionFor(press(Qt::Key_Z, Qt::ControlModifier, kZ)), HistoryAction::Undo);
        QCOMPARE(historyActionFor(press(Qt::Key_Y, Qt::ControlModifier, kY)), HistoryAction::Redo);
        QCOMPARE(historyActionFor(press(Qt::Key_Z, ctrlShift, kZ)), HistoryAction::Redo);
        // The Ukrainian layout.
        QCOMPARE(historyActionFor(press(kCyrillicYa, Qt::ControlModifier, kZ)), HistoryAction::Undo);
        QCOMPARE(historyActionFor(press(kCyrillicEn, Qt::ControlModifier, kY)), HistoryAction::Redo);
        QCOMPARE(historyActionFor(press(kCyrillicYa, ctrlShift, kZ)), HistoryAction::Redo);
        // The German one: the letters have changed places, the letter counts.
        QCOMPARE(historyActionFor(press(Qt::Key_Z, Qt::ControlModifier, kY)), HistoryAction::Undo);
        QCOMPARE(historyActionFor(press(Qt::Key_Y, Qt::ControlModifier, kZ)), HistoryAction::Redo);
        // Typed as text, and other keys.
        QVERIFY(!historyActionFor(press(Qt::Key_Z, Qt::NoModifier, kZ, QStringLiteral("z"))));
        QVERIFY(!historyActionFor(press(kCyrillicYa, Qt::NoModifier, kZ, QStringLiteral("я"))));
        QVERIFY(!historyActionFor(press(Qt::Key_A, Qt::ControlModifier, kA)));
        QVERIFY(!historyActionFor(press(Qt::Key_Y, ctrlShift, kY)));
        for (const HistoryKeyBinding &binding : historyKeyBindings()) {
            const QKeyEvent event = press(binding.key, binding.modifiers, binding.physical);
            QCOMPARE(historyActionFor(event), binding.action);
            QVERIFY(!historyShortcutText(binding.action).isEmpty());
            QVERIFY(!tabActionFor(event));
            QVERIFY(!transferActionFor(event));
            QVERIFY(!navigationActionFor(event));
            QVERIFY(!fileActionFor(event));
            QVERIFY(!selectionActionFor(event));
        }
    }

    void clipboardKeys()
    {
        const PhysicalKey c{0x43, 0x08, 54};
        const PhysicalKey x{0x58, 0x07, 53};
        const PhysicalKey v{0x56, 0x09, 55};
        const Qt::KeyboardModifiers ctrl = Qt::ControlModifier;
        const Qt::KeyboardModifiers ctrlShift = Qt::ControlModifier | Qt::ShiftModifier;
        QCOMPARE(clipboardActionFor(press(Qt::Key_C, ctrl, c)), ClipboardAction::Copy);
        QCOMPARE(clipboardActionFor(press(Qt::Key_X, ctrl, x)), ClipboardAction::Cut);
        QCOMPARE(clipboardActionFor(press(Qt::Key_V, ctrl, v)), ClipboardAction::Paste);
        QCOMPARE(clipboardActionFor(press(Qt::Key_C, ctrlShift, c)), ClipboardAction::CopyPath);
        // The Ukrainian layout: the keys type "с", "ч" and "м".
        QCOMPARE(clipboardActionFor(press(0x0421, ctrl, c)), ClipboardAction::Copy);
        QCOMPARE(clipboardActionFor(press(0x0427, ctrl, x)), ClipboardAction::Cut);
        QCOMPARE(clipboardActionFor(press(0x041C, ctrl, v)), ClipboardAction::Paste);
        QCOMPARE(clipboardActionFor(press(0x0421, ctrlShift, c)), ClipboardAction::CopyPath);
        // Typed as text, and other keys.
        QVERIFY(!clipboardActionFor(press(Qt::Key_C, Qt::NoModifier, c, QStringLiteral("c"))));
        QVERIFY(!clipboardActionFor(press(0x0421, Qt::NoModifier, c, QStringLiteral("с"))));
        QVERIFY(!clipboardActionFor(press(Qt::Key_V, ctrlShift, v)));
        QVERIFY(!clipboardActionFor(press(Qt::Key_Z, ctrl, kZ)));
        for (const ClipboardKeyBinding &binding : clipboardKeyBindings()) {
            const QKeyEvent event = press(binding.key, binding.modifiers, binding.physical);
            QCOMPARE(clipboardActionFor(event), binding.action);
            QVERIFY(!clipboardShortcutText(binding.action).isEmpty());
            QVERIFY(!tabActionFor(event));
            QVERIFY(!transferActionFor(event));
            QVERIFY(!navigationActionFor(event));
            QVERIFY(!fileActionFor(event));
            QVERIFY(!selectionActionFor(event));
            QVERIFY(!historyActionFor(event));
        }
    }

    // One catalog: every command has a key and a name; no key belongs to two commands.
    void catalog()
    {
        for (const FileAction action : {FileAction::Delete, FileAction::DeleteForGood, FileAction::Rename,
                                        FileAction::ChangeExtension, FileAction::NewFolder, FileAction::NewFile})
            QVERIFY(!fileActionName(action).isEmpty());
        for (const FileKeyBinding &binding : fileKeyBindings()) {
            const QKeyEvent event = press(binding.key, binding.modifiers, binding.physical);
            QCOMPARE(fileActionFor(event), binding.action);
            QVERIFY(!tabActionFor(event));
            QVERIFY(!transferActionFor(event));
            QVERIFY(!navigationActionFor(event));
        }
    }
};

QTEST_GUILESS_MAIN(TestFileKeys)

#include "tst_file_keys.moc"
