#pragma once

#include <QString>

#include "duo/core/actions/file_drag.h"

class QMimeData;

namespace duo::app {

// What the system knows about files on the clipboard or in a drag of another program that Qt does not
// pass on (task 031). One implementation per system, chosen by CMake; it is here and not in Core's
// Platform layer because Qt gives the system's data object only through a class of Qt Gui.

// One, made after the QApplication and gone before it: Qt must still be there when the converter of
// Windows leaves it (task 034: a static one crashed DUO at exit). Windows: core::platform::kWindowsFileList
// can be read while it lives.
class SystemDrop
{
public:
    SystemDrop();
    ~SystemDrop();
    SystemDrop(const SystemDrop &) = delete;
    SystemDrop &operator=(const SystemDrop &) = delete;
};

// The hint of the system at the mouse (Windows: "→ Move to Photos", drawn by the program the files
// come from). `effect` None takes it away. False: this drag has none, DUO shows its own.
bool showSystemDropHint(const QMimeData &data, core::DropEffect effect, const QString &folder);

} // namespace duo::app
