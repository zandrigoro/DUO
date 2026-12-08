#pragma once

class QMenu;

namespace duo::app {

// Our own check mark for a menu's checkable items (task 011, shared since task 019). On
// Windows the windows11 style draws its check mark with a glyph of the "Segoe Fluent Icons"
// font, and DUO's empty placeholder font of that family (titlebar_fonts.h) makes it invisible.
// A small painted tick in the item's text colour instead, in the place the style keeps for
// it; the same on every OS, for check boxes and for exclusive (radio) items alike. No font
// glyph, so no font scan.
// The style is owned by `menu`.
void useOwnCheckMarks(QMenu *menu);

} // namespace duo::app
