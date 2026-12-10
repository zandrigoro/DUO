#pragma once

#include "duo/core/actions/file_opener.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/navigation/address_segments.h"
#include "duo/core/navigation/folder_drop_down.h"

#include <QString>
#include <QStringList>

#include <memory>

namespace duo::core {

// What navigateToTypedPath() did.
enum class TypedPathResult {
    Folder,   // the folder is shown (it may already have been shown)
    File,     // the file's folder is shown and the file is focused
    NotFound, // nothing exists there (or the text is empty): history unchanged
};

// Navigation of one pane, always in its active tab ("navigation always in the current tab"):
// open a folder of the list, back, forward, up, a previous place, a typed path. All moves go
// through the tab's history (WindowLayoutState), which emits changed() once for a real move and
// nothing for a move that is not possible. The list (PaneList) focuses the folder the tab came
// out of after going back or up; the tree (PaneTree) follows on its own.
// The window only shows the state and calls these operations.
class PaneNavigator
{
public:
    // `home` is the folder "~" means (default: QDir::homePath()).
    PaneNavigator(WindowLayoutState &state, PaneList &list, QString home = {});

    PaneSide side() const { return m_list.side(); }

    // A folder in `row` opens in the current tab. False: a file, or a row out of range.
    bool openItem(int row);
    // What a double-click on `row` opens with FileOpener: that file.
    ItemsToOpen fileOfRow(int row) const;
    // What Enter opens with it while the keyboard is on a file: the selected files, or that one
    // when nothing is selected.
    ItemsToOpen selectedFiles() const;
    // Ctrl+click or a middle click on a row: a folder opens in a new tab after the active one
    // (WindowLayoutState::openInNewTab), in front only when `activate`; always a new tab, even
    // when that folder is open already. A file or a row out of range: nothing (false).
    bool openItemInNewTab(int row, bool activate);
    // The path of the folder in `row`; empty for a file or a row out of range.
    QString folderPathOfRow(int row) const;

    void goBack();
    void goForward();
    // To the parent folder; at a drive or file-system root (or for a tab without a folder)
    // nothing.
    void goUp();
    // To the n-th previous place (0 = the one goBack() leads to), as previousPlaces() lists
    // them. An index out of range does nothing.
    void goToHistoryEntry(int n);

    bool canGoBack() const;
    bool canGoForward() const;
    bool canGoUp() const;

    // The previous places of the active tab, newest first: the display path of each
    // (native separators; empty for a target without a path).
    QStringList previousPlaces() const;

    // The folder the address field shows: the active tab's folder path with native separators,
    // or empty when the tab shows no folder.
    QString currentDisplayPath() const;

    // The address field: see resolveTypedPath() for what is accepted. An existing folder is
    // shown; for an existing file its folder is shown and the file is focused. The path takes
    // the disk's own letter case where the disk ignores case ("c:\windows" -> "C:\Windows").
    TypedPathResult navigateToTypedPath(const QString &text);

    // The address segments of the active tab's folder (see addressSegments), for this OS.
    QList<AddressSegment> segments() const;
    // A click on a segment: that folder in the current tab, one move. The last segment (the
    // current folder) and an index out of range do nothing. Going to an ancestor focuses the
    // folder the tab came out of (PaneList).
    void openSegment(int index);
    // A folder chosen in a segment's drop-down (or any folder path): one move, in the current
    // tab. An empty path does nothing.
    void openFolder(const QString &path);
    // A place from the history journal, in the current tab: as openFolder(), but a folder that
    // no longer exists opens its nearest existing parent with the vanished-folder message.
    void openRememberedFolder(const QString &path);
    // The same in a new tab (Ctrl+click, middle click), the current folder's segment too.
    bool openSegmentInNewTab(int index, bool activate);
    bool openFolderInNewTab(const QString &path, bool activate);
    // The drop-down of segment `index`: its folders are being read; the folder that is the
    // next segment of the current path is marked. nullptr for an index out of range.
    std::unique_ptr<FolderDropDown> dropDownFor(int index, QObject *parent = nullptr) const;

private:
    QString currentFolder() const;
    // The parent folder of `path`, or empty at a root.
    static QString parentFolder(const QString &path);
    // The path with each part spelled as on disk (case-insensitive disks only).
    static QString diskCase(const QString &path);

    WindowLayoutState &m_state;
    PaneList &m_list;
    QString m_home;
};

} // namespace duo::core
