#pragma once

#include <QtTypes>

class QPainter;
class QPalette;
class QRect;

namespace duo::app {

// What the styles leave out of a list with several selected items (task 023).

// A tint of the accent colour behind a selected row or tile: the windows11 style marks it only
// with a grey that can hardly be seen in Light. Styles that fill the selection cover it.
void paintSelectedBack(QPainter *painter, const QRect &rect, const QPalette &palette);

// The frame of the keyboard's row or tile, which may be not selected. Qt draws one around the
// rows of a QTreeView (not on macOS), and none around the tiles of a QListView.
void paintFocusFrame(QPainter *painter, const QRect &rect, const QPalette &palette);

// The folder a drag would drop into (task 031): a stronger tint and a frame of the accent colour.
void paintDropTarget(QPainter *painter, const QRect &rect, const QPalette &palette);

// The icon and the text of an item that was cut (task 026).
inline constexpr qreal kCutOpacity = 0.5;

} // namespace duo::app
