#pragma once

#include <QIcon>

namespace duo::app {

// The generic folder and file icons, looked up once for all list views. On Windows each style
// icon is a shell lookup (folder ~30 ms, file ~12 ms on a test PC). The first view's
// constructor does it, before the window is shown: done in the first paint of the rows, it
// was a UI stall of ~60 ms while a big folder was being read.
// System file icons come later through the Platform layer.
struct ListIcons
{
    QIcon folder;
    QIcon file;
};

const ListIcons &listIcons();

} // namespace duo::app
