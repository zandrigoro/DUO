#pragma once

#include "duo/core/layout/window_layout_state.h"
#include "duo/core/model/workspace.h"

#include <QJsonObject>
#include <QList>
#include <QRect>
#include <QString>

#include <optional>

namespace duo::core {

// Where the main window was: its normal (not maximized) frame in screen coordinates, whether
// it was maximized, and the name of the screen it was on.
struct WindowGeometry
{
    QRect normal;
    bool maximized = false;
    QString screen;

    bool operator==(const WindowGeometry &) const = default;
};

// Everything DUO keeps between runs (task 017): the workspace (both panes with their tabs,
// view states, trees and closed tabs), the layout choices, the window geometry and the flat
// settings. Not kept: the back / forward history of the tabs, listings, remote places.
struct SavedState
{
    Workspace workspace;
    LayoutChoices layout;
    std::optional<WindowGeometry> window; // none: the default size, centred
    bool showHidden = false;
    // "Save history" (task 018): when off, the closed-tab stacks are written empty (they still
    // work in memory for this run) and the history journal is not written.
    bool saveHistory = true;
    // The question before deleting for good (task 022): on a disk without a Trash, and after
    // Shift+Delete. Off after "do not ask again".
    bool askDeleteWithoutTrash = true;
    bool askDeleteForGood = true;
};

// The version of the file format this DUO writes.
inline constexpr int kStateVersion = 1;

// A screen that is connected now: its name and the part a window may use.
struct ScreenArea
{
    QString name;
    QRect available;
};

namespace json {

// {"version": 1, "workspace": {...}, "layout": {...}, "window": {...}, "settings": {...}}
// With saveHistory off, the panes' closed-tab stacks are written empty.
QJsonObject toJson(const SavedState &state);

// How reading a saved state went.
enum class StateReadResult {
    Ok,
    NewerVersion, // written by a newer DUO: what is known was read
    Invalid,      // not a saved state of DUO: the defaults were used
};

// Reads a saved state; missing fields (and whole missing parts) get the value in `defaults`,
// unknown fields are ignored. The result is always usable (see normalizedWorkspace).
SavedState savedStateFromJson(const QJsonObject &object, const SavedState &defaults,
                              StateReadResult *result = nullptr);

} // namespace json

// Makes a read workspace usable: a pane without tabs gets the pane of `defaults`, active
// indexes are kept in range, the closed-tab stacks keep at most
// WindowLayoutState::kClosedTabLimit tabs (the newest), tree widths are not negative.
Workspace normalizedWorkspace(Workspace workspace, const Workspace &defaults);

// Where the window opens. The saved frame is used when it fits on a screen connected now:
// the middle of its top edge is on that screen and at least half of the frame is (a frame
// larger than that screen is first made as large as the screen). Otherwise the default size,
// centred on the saved screen when it is still there, else on the primary one. Never smaller
// than minimumWindowSize(). `primary` is an index into `screens`. Maximized is kept.
WindowGeometry fitWindowGeometry(const std::optional<WindowGeometry> &saved,
                                 const QList<ScreenArea> &screens, int primary);

} // namespace duo::core
