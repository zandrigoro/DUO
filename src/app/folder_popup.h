#pragma once

#include <QFrame>
#include <QSet>
#include <QString>

#include <memory>

#include "duo/core/navigation/folder_drop_down.h"
#include "open_mode.h"

class QLabel;
class QLineEdit;
class QListView;

namespace duo::app {

// The drop-down of an address segment: a popup list of the folders of that segment (Core's
// FolderDropDown) under its arrow. More than about 10 folders: a search field at the top,
// focused at once; typing filters. ↑ ↓ move the selection, Enter or a click goes there, Esc
// closes. The marked folder (the next segment of the current path) is bold. While reading,
// one line "…"; an unreadable folder: "No access". At most about 20 rows high, as wide as the
// longest name up to half the window. Deletes itself when closed.
// Ctrl+click or a middle click opens a folder in a new tab behind and keeps the list open
// (list, selection, scroll and filter unchanged), so several folders can be opened from one
// open; each such folder gets a small grey dot at the right edge until the list closes.
// Ctrl+Shift+click or Shift+middle click opens it in a new tab in front and closes the list.
class FolderPopup : public QFrame
{
    Q_OBJECT

public:
    FolderPopup(std::unique_ptr<core::FolderDropDown> dropDown, QWidget *parent);
    ~FolderPopup() override;

    core::FolderDropDown *dropDown() const { return m_dropDown.get(); }
    QListView *listView() const { return m_list; }
    QLineEdit *searchField() const { return m_search; }

    // Shows the popup with its top-left corner at `globalPosition`.
    void popup(const QPoint &globalPosition);

signals:
    // A folder was chosen: Enter or a click in the current tab, Ctrl+click or a middle click in
    // a new tab (see openInFor()). The popup closes first, except for OpenIn::NewTabBehind.
    void activated(const QString &path, duo::app::OpenIn openIn);
    // The popup closed (chosen or not).
    void closed();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void onStatus();
    void onSelection(int row);
    void activate(int row, OpenIn openIn = OpenIn::CurrentTab);
    void updateSize();
    // Handles the keys of the field and the list; true when used.
    bool handleKey(QKeyEvent *event);

    std::unique_ptr<core::FolderDropDown> m_dropDown;
    QLineEdit *m_search = nullptr;
    QListView *m_list = nullptr;
    QLabel *m_message = nullptr;
    QPoint m_position;
    int m_listWidth = 0; // the list's width for its longest names; 0 = not measured yet
    bool m_activated = false;
    int m_pressedRow = -1;
    QSet<QString> m_openedBehind; // paths opened in a tab behind from this open (the dots)
};

} // namespace duo::app
