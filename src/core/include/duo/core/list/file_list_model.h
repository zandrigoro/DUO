#pragma once

#include "duo/core/folders/folder_item.h"
#include "duo/core/list/folder_refresh.h"
#include "duo/core/model/view_state.h"

#include <QAbstractTableModel>
#include <QList>
#include <QLocale>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

namespace duo::core {

// The columns of the table view (the model's column numbers). Which of them are shown, in
// which order and how wide, is the tab's ViewState::columns (see file_list_columns.h).
enum class FileListColumn {
    Name = 0,
    Ext,
    Size,
    Modified,
    Created,
    Accessed,
    Attributes,
};
inline constexpr int kFileListColumnCount = 7;

// Stable ids, as stored in SortState::column and ColumnState::id.
QString fileListColumnId(FileListColumn column);
std::optional<FileListColumn> fileListColumnFromId(const QString &id);

// A folder listing made ready for sorting. Building it is the slow part (Unicode
// normalization and collation of every name), so it runs on a worker thread
// (prepareListing); sorting a prepared listing afterwards only compares integers.
struct PreparedListing
{
    QList<FolderItem> items;
    // Position of each item in name order (all distinct): shown name (without the
    // extension), then the extension, then a fixed order.
    std::vector<int> nameRank;
    // Position of the extension in collation order (equal for "JPG" and "jpg"); -1 = none.
    std::vector<int> extRank;
    // Length of the shown name of each item; the extension (if any) starts after it and a dot.
    std::vector<qsizetype> baseLength;
};

// A file name split as Total Commander shows it: the shown name and the last extension, as
// written in the name (no case change, no dot). A folder has no extension; neither has a name
// without a dot, ending with a dot ("file."), or starting with its only dot (".gitignore").
struct SplitName
{
    QString base;
    QString ext;
};
SplitName splitFileName(const QString &name, bool isFolder);

// Builds the sort data. Names are compared in Unicode NFC, with `locale`'s alphabet,
// case-insensitive, numbers in natural order (file2 before file10). Thread-safe.
// The C locale (for example LANG=C on Linux) is collated as English: Qt's collator compares
// plain code points for it and ignores the numeric mode.
PreparedListing prepareListing(QList<FolderItem> items, const QLocale &locale);

// Words the table shows that Core must not hard-code (they are translated in the app).
struct FileListTexts
{
    QStringList headers; // one per column, in FileListColumn order
    // Size column for sizes under 1 KB: %1 is the byte count, as a short unit like the
    // other sizes ("812 B"; Ukrainian "812 Б"), no plural word.
    QString smallSize;
    // Tooltip of a size cell; %1 is the exact byte count with digit grouping.
    QString exactSizeTooltip;
};

// The Size column text: compact units of `locale` ("121 KB", "4.5 MB"; 1024-based, one
// decimal under 10), or texts.smallSize under 1 KB (the count without digit grouping).
QString formatFileSize(qint64 bytes, const QLocale &locale, const FileListTexts &texts);

// The Attributes column text. Windows: the letters R H S A (read-only, hidden, system, archive)
// in this fixed order, "-" for a missing one ("-H-A"). Linux and macOS: the permissions as
// "rwxr-xr-x". Empty when unknown. Sorting by this text in code-point order is the same as
// sorting by ItemAttributes::bits.
QString formatAttributes(const ItemAttributes &attributes);

// The rows of one pane's list as a table: Name (without extension), Ext, Size, Modified,
// Created, Accessed, Attributes (the view hides the columns the tab does not show).
// Holds the items, the sort order and the hidden filter; the view only shows it.
//
// Sorting: folders are always before files (both directions); then the sort column;
// empty values (unknown size, date or attributes, no extension) are always last; ties by name
// ascending. Attributes sort by their shown text.
// Name sorts by the shown name, ties by extension; Ext ties by name.
// Sort and filter changes reset the model; the focused item is kept (focusedRow()).
// A re-read of the same folder is merged in by difference (applyRefresh): no reset.
class FileListModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Role {
        RawValueRole = Qt::UserRole + 1, // name, ext, attributes (QString, as shown), size (qint64 or invalid), dates (QDateTime UTC)
        FullNameRole,                    // the whole name with its extension (QString), any column
        IsFolderRole,
        IsHiddenRole,
    };

    explicit FileListModel(QObject *parent = nullptr);

    // Display: sizes (compact units; exact byte count in the tooltip) and dates in this locale (default: the system locale).
    void setDisplayLocale(const QLocale &locale) { m_locale = locale; }
    void setTexts(FileListTexts texts);

    // Replaces all rows. The focus moves to the shown item called `focusName` (NFC, with the
    // given case rule) when there is one, otherwise to the first row.
    void setListing(PreparedListing listing, const QString &focusName = {},
                    Qt::CaseSensitivity nameCase = Qt::CaseSensitive);
    void clear();

    // Merges a new read of the shown folder: `diff` compares `listing` with the items now held
    // (diffListings(items(), listing.items)). Removed, added and changed rows are reported as
    // row removals, insertions and data changes; when the order of the remaining rows changed
    // too (a changed size while sorted by size, a renamed item), or there are many separate
    // runs, as one layout change. The sort and the hidden filter stay. Persistent indexes
    // (the views' current row and scroll anchor) follow their items. The focused item stays
    // focused; when it is gone, the next remaining item below it is focused (else the one
    // above). Nothing at all happens when the diff has no change. Emits refreshed() at the end
    // of a real change.
    void applyRefresh(PreparedListing listing, const ListingDiff &diff);

    // The listing shown (items with their sort data), as given to setListing() or
    // applyRefresh(). Copying it is cheap for the items (shared) and linear for the sort data.
    const PreparedListing &listing() const { return m_listing; }

    // The items of the shown folder (all of them, hidden ones too), in read order.
    const QList<FolderItem> &items() const { return m_listing.items; }

    SortState sortState() const { return m_sort; }
    void setSort(const SortState &sort);

    bool showHidden() const { return m_showHidden; }
    void setShowHidden(bool show);

    // Counts: all items, rows shown, hidden items not shown (0 while "Show hidden" is on).
    qsizetype totalCount() const { return m_listing.items.size(); }
    qsizetype hiddenNotShownCount() const;

    // The focused row, kept across sort and filter changes while its item is shown; -1 = none.
    int focusedRow() const;
    void setFocusedRow(int row);
    // Moves the focus to the shown item called `name` (NFC, with the given case rule) and
    // emits focusMoved(). Returns false and changes nothing when no shown item has that name.
    bool focusItemNamed(const QString &name, Qt::CaseSensitivity nameCase);

    const FolderItem &itemAt(int row) const;

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

signals:
    // The focus was moved by focusItemNamed() (not by a reset); the views show it.
    void focusMoved();
    // applyRefresh() changed the rows. The views put their current row on focusedRow()
    // without scrolling.
    void refreshed();

private:
    int shownItemNamed(const QString &name, Qt::CaseSensitivity nameCase) const;
    void rebuildRows();
    // The shown rows of the first `count` items of `listing`, sorted; counts the hidden ones.
    std::vector<int> sortedRows(const PreparedListing &listing, std::size_t count,
                                qsizetype &hiddenCount) const;
    QString formatTime(const QDateTime &utc) const;
    int itemOfRow(int row) const { return m_rows[static_cast<std::size_t>(row)]; }

    PreparedListing m_listing;
    std::vector<int> m_rows; // item index of each shown row, in sort order
    SortState m_sort;
    bool m_showHidden = false;
    int m_focusedItem = -1; // item index, not row
    qsizetype m_hiddenCount = 0;
    bool m_refreshing = false; // inside applyRefresh(): the views do not move the focus
    QLocale m_locale = QLocale::system();
    FileListTexts m_texts;
};

} // namespace duo::core
