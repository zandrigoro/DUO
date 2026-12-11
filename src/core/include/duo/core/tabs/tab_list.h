#pragma once

#include "duo/core/layout/window_layout_state.h"
#include "duo/core/model/tab.h"

#include <QAbstractListModel>
#include <QString>

#include <vector>

namespace duo::core {

// The name of a folder as a tab or a list shows it: its last segment; a drive or file-system
// root as itself ("C:", "/"). Empty for an empty path.
QString folderTitle(const QString &path);

// The name a tab shows: its folder's name; a drive or file-system root as itself ("C:", "/").
// Empty for a tab that shows no folder (the app shows its own text then).
QString tabTitle(const Tab &tab);
// The folder a tab shows, as Core keeps paths; empty for a tab that shows no folder.
QString tabFolderPath(const Tab &tab);
// The full path of a tab's folder with native separators (its tooltip); empty for no folder.
QString tabDisplayPath(const Tab &tab);

// The "All tabs" list of one pane (the ▾ button at the end of the tab row): the pane's tabs as
// they were when it was made, name and path. The rows are the tabs that match the filter
// (case-insensitive, NFC, anywhere in the name). One row is selected: with an
// empty filter the active tab, after a filter change the first match. The same rules as the
// address drop-down (FolderDropDown). Going to a tab is
// WindowLayoutState::setActiveTabIndex(side, tabIndexAt(row)).
class TabListModel : public QAbstractListModel
{
    Q_OBJECT

public:
    // More tabs than this: the list shows a search field.
    static constexpr int kSearchFieldAbove = 10;

    enum Role {
        PathRole = Qt::UserRole + 1, // QString: the folder path, native separators
        IsActiveRole,                // bool: the active tab of the pane
        TabIndexRole,                // int: the tab's place in the row
    };

    TabListModel(const WindowLayoutState &state, PaneSide side, QObject *parent = nullptr);

    int totalCount() const { return static_cast<int>(m_entries.size()); }
    bool showsSearchField() const { return totalCount() > kSearchFieldAbove; }

    const QString &filter() const { return m_filter; }
    void setFilter(const QString &text);

    // -1 when there are no rows.
    int selectedRow() const { return m_selected; }
    void setSelectedRow(int row);
    // Moves the selection by `delta` rows, stopping at the first and the last row.
    void moveSelection(int delta);

    // The tab's place in the row, or -1 for a row out of range.
    int tabIndexAt(int row) const;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

signals:
    void selectionChanged(int row);

private:
    struct Entry
    {
        QString title;
        QString path;
        QString key; // NFC, case folded: the title
        bool active = false;
    };
    void applyFilter();

    std::vector<Entry> m_entries; // all tabs, in row order
    std::vector<int> m_rows;      // the entries that match the filter
    QString m_filter;
    QString m_filterKey;
    int m_selected = -1;
};

} // namespace duo::core
