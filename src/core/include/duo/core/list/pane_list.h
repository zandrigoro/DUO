#pragma once

#include "duo/core/folders/folder_source.h"
#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/file_list_model.h"
#include "duo/core/list/list_settings.h"

#include <QFuture>
#include <QFutureWatcher>
#include <QLocale>
#include <QObject>
#include <QUuid>

#include <array>
#include <functional>
#include <memory>
#include <optional>

namespace duo::core {

// The result of reading a folder and preparing it for sorting (on a worker thread).
struct PreparedRead
{
    std::optional<UnavailableReason> unavailable;
    PreparedListing listing;
};

// The list of one pane: follows the pane's active tab, reads its folder in the background and
// fills the FileListModel. When the tab moves out of a folder to one that contains it (up,
// back, a tree click), the folder it came out of is focused after the read; otherwise the
// first row. Sort and columns (shown, order, widths) are kept in the tab's
// ViewState (in memory).
// The window only shows it and passes the user's actions on.
class PaneList : public QObject
{
    Q_OBJECT

public:
    enum class Status {
        NoFolder,    // the active tab shows nothing that can be listed
        Reading,     // readProgress() objects read so far
        Ready,
        Unavailable, // unavailableReason() says why
    };

    // registry must outlive this object. The first read starts in the constructor.
    PaneList(WindowLayoutState &state, PaneSide side, ListSettings &settings,
             const FolderSourceRegistry &registry, QObject *parent = nullptr);
    // Cancels a running read ("pane closed").
    ~PaneList() override;

    PaneSide side() const { return m_side; }
    ListSettings &settings() const { return m_settings; }
    const FolderSourceRegistry &registry() const { return m_registry; }
    FileListModel *model() { return &m_model; }
    const FileListModel *model() const { return &m_model; }

    Status status() const { return m_status; }
    qsizetype readProgress() const { return m_progress; }
    std::optional<UnavailableReason> unavailableReason() const { return m_reason; }
    // The folder being shown (the active tab's folder path; empty for other targets).
    QString folderPath() const;

    // Puts the focus on the item called `name` in the shown folder: now when the list is
    // ready, after the read when it is still being read. Nothing when there is no such item.
    void focusItemNamed(const QString &name);

    // The alphabet for sorting names (default: the system locale). Used by the next read.
    void setCollationLocale(const QLocale &locale) { m_collationLocale = locale; }

    // A click on a column header: sorts by that column ascending, or reverses the direction
    // when it is already the sort column. Stored in the tab's ViewState.
    void sortBy(FileListColumn column);

    // The active tab's columns: all of them, in its order, with visibility and width (see
    // completeFileListColumns). Name is always first and shown.
    QList<ColumnState> columns() const;
    bool isColumnVisible(FileListColumn column) const;
    // Shows or hides a column. Name cannot be hidden (ignored).
    void setColumnVisible(FileListColumn column, bool visible);
    // Moves a column to `position` in columns(). Name stays first: moving Name is ignored and
    // a position before 1 means 1.
    void moveColumn(FileListColumn column, int position);

    // Width chosen by the user, stored in the tab's ViewState; 0 = not set (view default).
    int columnWidth(FileListColumn column) const;
    // Sets the width, never below the column's minimum width.
    void setColumnWidth(FileListColumn column, int width);

    // The narrowest a column may be, in pixels (the app measures it from the font and the
    // locale; 0 = no minimum). A rule for this pane's views; not stored in the tab.
    int columnMinimumWidth(FileListColumn column) const;
    void setColumnMinimumWidth(FileListColumn column, int width);

    // Table or icons, from the active tab's ViewState. Changes come with viewChanged().
    ViewMode viewMode() const { return m_state.activeTabViewMode(m_side); }
    // The view mode button: table <-> icons, stored in the tab's ViewState.
    void toggleViewMode() { m_state.toggleActiveTabViewMode(m_side); }

signals:
    // Status, progress or counts changed.
    void statusChanged();
    // The shown view state changed: another tab, or its sort, columns or view mode.
    // Once per real change; never for a change that changes nothing.
    void viewChanged();

private:
    void syncWithTab();
    void applyTabView();
    void startRead(const Target &target);
    void cancelRead();
    void onReadProgress(int value);
    void onPrepared();
    ViewState currentView() const;
    // Applies `change` to the complete column list; stores it only if that changes something.
    void changeColumns(const std::function<void(QList<ColumnState> &)> &change);

    WindowLayoutState &m_state;
    PaneSide m_side;
    ListSettings &m_settings;
    const FolderSourceRegistry &m_registry;
    FileListModel m_model;
    QLocale m_collationLocale = QLocale::system();
    std::array<int, kFileListColumnCount> m_minimumWidths{};

    // What is loaded: the tab and its target when the read started.
    std::optional<QUuid> m_tabId;
    std::optional<Target> m_target;

    std::unique_ptr<FolderSource> m_source;
    QFuture<FolderReadResult> m_readFuture;
    QFuture<PreparedRead> m_preparedFuture;
    QFutureWatcher<FolderReadResult> m_readWatcher;
    QFutureWatcher<PreparedRead> m_preparedWatcher;

    // The item to focus when the running read is done (see syncWithTab); empty = first row.
    QString m_focusAfterRead;

    Status m_status = Status::NoFolder;
    qsizetype m_progress = 0;
    std::optional<UnavailableReason> m_reason;
};

} // namespace duo::core
