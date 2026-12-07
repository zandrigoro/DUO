#pragma once

#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/model/target_availability.h"

#include <QAbstractListModel>
#include <QFuture>
#include <QFutureWatcher>
#include <QLocale>
#include <QString>

#include <memory>
#include <optional>
#include <vector>

namespace duo::core {

// The folders of one folder, for the drop-down next to an address segment. Read once on a
// worker thread through the folder sources: folders only, in list order (natural order,
// collation of the locale), hidden ones per ListSettings::showHidden(). While reading the
// model has no rows (status Reading); an unreadable folder ends Unavailable.
//
// The rows are the folders that match the filter (case-insensitive, NFC, anywhere in the
// name). One row is selected: with an empty filter the marked folder (the next segment of
// the current path) or else the first one; after a filter change the first match.
// The window only shows it; going to a folder is PaneNavigator::openFolder(pathAt(row)).
class FolderDropDown : public QAbstractListModel
{
    Q_OBJECT

public:
    // More folders than this: the drop-down shows a search field.
    static constexpr int kSearchFieldAbove = 10;

    enum class Status {
        Reading,
        Ready,
        Unavailable,
    };

    enum Role {
        PathRole = Qt::UserRole + 1, // QString: the folder's path
        IsMarkedRole,                // bool: the next segment of the current path
    };

    // registry and settings must outlive this object.
    FolderDropDown(const FolderSourceRegistry &registry, ListSettings &settings,
                   QObject *parent = nullptr);
    ~FolderDropDown() override;

    // The alphabet for sorting names (default: the system locale). Used by the next read.
    void setCollationLocale(const QLocale &locale) { m_collationLocale = locale; }

    // Starts reading `folderPath` (a running read is canceled). `markedName`: the folder of it
    // that is on the current path (empty: none).
    void open(const QString &folderPath, const QString &markedName = {});

    const QString &folderPath() const { return m_folderPath; }
    Status status() const { return m_status; }
    std::optional<UnavailableReason> unavailableReason() const { return m_reason; }

    // The folders shown without a filter (hidden ones counted only when shown).
    int totalCount() const { return static_cast<int>(m_visible.size()); }
    // A search field above the list (more than kSearchFieldAbove folders).
    bool showsSearchField() const { return totalCount() > kSearchFieldAbove; }

    const QString &filter() const { return m_filter; }
    void setFilter(const QString &text);

    // -1 when there are no rows.
    int selectedRow() const { return m_selected; }
    void setSelectedRow(int row);
    // Moves the selection by `delta` rows, stopping at the first and the last row.
    void moveSelection(int delta);

    // The marked folder's row, or -1 (not shown, or filtered out).
    int markedRow() const;

    QString nameAt(int row) const;
    QString pathAt(int row) const;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    // One folder as read (public for the worker-thread helper).
    struct Entry
    {
        QString name;
        QString key; // NFC, case folded: what the filter compares
        bool hidden = false;
        bool marked = false;
    };
    struct Read
    {
        std::optional<UnavailableReason> unavailable;
        std::vector<Entry> entries;
    };

signals:
    // Reading finished (Ready or Unavailable).
    void statusChanged();
    // The selected row changed (also after a filter change).
    void selectionChanged(int row);

private:
    void onRead();
    void rebuildVisible();
    void applyFilter();

    const FolderSourceRegistry &m_registry;
    ListSettings &m_settings;
    QLocale m_collationLocale = QLocale::system();

    QString m_folderPath;
    Status m_status = Status::Ready;
    std::optional<UnavailableReason> m_reason;
    std::unique_ptr<FolderSource> m_source;
    QFuture<Read> m_future;
    QFutureWatcher<Read> m_watcher;

    std::vector<Entry> m_entries;   // all folders, in list order
    std::vector<int> m_visible;     // m_entries shown by the hidden setting
    std::vector<int> m_rows;        // m_entries matching the filter (subset of m_visible)
    QString m_filter;
    QString m_filterKey;
    int m_selected = -1;
};

} // namespace duo::core
