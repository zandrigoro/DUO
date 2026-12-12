#pragma once

#include "duo/core/folders/folder_item.h"
#include "duo/core/list/file_list_column.h"
#include "duo/core/list/folder_refresh.h"
#include "duo/core/model/view_state.h"
#include "duo/core/search/column_filters.h"
#include "duo/core/search/name_matcher.h"

#include <QAbstractTableModel>
#include <QList>
#include <QLocale>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>
#include <utility>
#include <vector>

namespace duo::core {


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
    // Position of the item's folder (FolderItem::folder) in collation order, its parts compared
    // one by one; 0 for the shown folder itself (all items of an ordinary listing).
    std::vector<int> folderRank;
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
//
// Selection (task 023): which items are selected, apart from the focused one (the keyboard's
// place; it may be selected or not). Both views of the pane show this one selection and tell it
// what the user did. Only shown items can be selected. It stays through a sort and a re-read of
// the folder (items that are gone or hidden now drop out); another listing starts with nothing
// selected. The list has no ".." row, so a parent folder can never be part of it.
// An item that a plain click or an arrow came to is selected but not marked: Space marks it
// and keeps it. Every other way the user selects marks, and Space takes a marked item off.
class FileListModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Role {
        RawValueRole = Qt::UserRole + 1, // name, ext, attributes (QString, as shown), size (qint64 or invalid), dates (QDateTime UTC)
        FullNameRole,                    // the whole name with its extension (QString), any column
        IsFolderRole,
        IsHiddenRole,
        RelativePathRole,                // FolderItem::relativePath() (QString), any column
    };

    // What a click or a cursor key does with the row it comes to.
    enum class SelectMode {
        Only,     // this row and no other (a click, ↓)
        Toggle,   // adds or removes this row (Ctrl+click)
        Range,    // the rows from the anchor to this one and no other (Shift+click, Shift+↓)
        AddRange, // adds those rows (Ctrl+Shift+click)
    };
    struct Selection
    {
        int items = 0;   // files and folders
        int folders = 0; // of them folders
        qint64 bytes = 0; // of the files; what is inside folders is not counted
        bool operator==(const Selection &) const = default;
    };
    using RowRun = std::pair<int, int>; // first and last row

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

    // The name filter (task 035): only the items whose names match are shown (with the hidden
    // filter on top). Like a sort it resets the model; the focused item stays when it is
    // still shown, else the first row is focused. Only shown items stay selected.
    const NameMatcher &nameFilter() const { return m_nameFilter; }
    void setNameFilter(const NameMatcher &filter);
    // Items the name filter and the column filters leave out (of those the hidden filter shows).
    qsizetype filteredOutCount() const { return m_filteredOut; }
    // The part of the row's whole name the filter text was found in, to draw it marked.
    std::optional<NameMatcher::Part> matchedPart(int row) const;

    // The column filters (task 036): only the items that pass all of them are shown (with the
    // name filter and the hidden filter). Like the name filter, a change keeps the focused item
    // when it is still shown and keeps only shown items selected; it does not sort again.
    // The date groups count days back from `clock.today`.
    const ColumnFilters &columnFilters() const { return m_columnFilters; }
    void setColumnFilters(const ColumnFilters &filters, const FilterClock &clock = FilterClock::now());

    // One entry of a column's filter options, with the number of items it would show: counted
    // over the items shown before that column's own filter (the hidden filter, the name filter
    // and the other columns' filters apply).
    struct FilterEntry
    {
        QString key;   // List: listKey(); Size, Date: the group number; Attributes: the AttributeFilterBit
        QString label; // List: the value as shown (Ext as written, Folder with the system's separators)
        qsizetype count = 0;
        bool operator==(const FilterEntry &) const = default;
    };
    // List: one entry per value in the list, ticked values that are not in it too (count 0),
    // sorted by label (no extension and the start folder first). Size, Date: one per ready
    // group, in order (Size counts files only). Attributes: hidden, read-only, and system when
    // the items have Windows attributes. Name: none.
    std::vector<FilterEntry> filterEntries(FileListColumn column) const;

    // The focus, the anchor and the selection, to put back on the same listing later (a tab's
    // search results while another tab is shown, task 036).
    struct Place
    {
        int focusedItem = -1;
        int anchorItem = -1;
        std::vector<char> selected;
    };
    Place place() const;
    // After setListing() with the listing the place was taken from.
    void restorePlace(Place place);

    // The focused row, kept across sort and filter changes while its item is shown; -1 = none.
    int focusedRow() const;
    void setFocusedRow(int row);
    // Moves the focus to the shown item called `name` (NFC, with the given case rule) and
    // emits focusMoved(). Returns false and changes nothing when no shown item has that name.
    bool focusItemNamed(const QString &name, Qt::CaseSensitivity nameCase);

    const FolderItem &itemAt(int row) const;

    bool isRowSelected(int row) const;
    const Selection &selection() const { return m_selection; }
    // The row gets the focus too. The anchor of the ranges is the last row of Only or Toggle,
    // at first the focused row.
    void selectRow(int row, SelectMode mode);
    // Space: marks the focused row, or takes it off when it was marked already, and moves the
    // focus one row down.
    void toggleFocusedRow();
    void selectAllRows();
    void invertSelection();
    void clearSelection();
    // Selects the shown items with these names (NFC, with the given case rule) and no others,
    // the first one focused. Returns how many there are; with none nothing changes. DUO does
    // this, not the user: they are not marked.
    int selectNames(const QStringList &names, Qt::CaseSensitivity nameCase);
    // The rubber band: while it is drawn, the rows it touches are selected, with
    // `keepSelection` together with what was selected before.
    void beginBand(bool keepSelection);
    void setBandRows(const QList<RowRun> &runs);
    void endBand();
    // What F5, F6 and Delete work on, in the shown order: the names of the selected items, or
    // of the focused one when nothing is selected.
    QStringList namesToActOn() const;

    // The names in this folder that were cut and not pasted yet (FileClipboard, task 026): the
    // views draw them faded.
    void setCutNames(const QSet<QString> &names);
    bool isRowCut(int row) const;

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

signals:
    // The focus was moved by focusItemNamed() (not by a reset); the views show it.
    void focusMoved();
    // The selection may have changed, and with it the focused row (Space, a click).
    void selectionChanged();
    // Other items are cut now.
    void cutChanged();
    // applyRefresh() changed the rows. The views put their current row on focusedRow()
    // without scrolling.
    void refreshed();

private:
    int shownItemNamed(const QString &name, Qt::CaseSensitivity nameCase) const;
    void rebuildRows();
    // What the filters need of each item of a listing: foldName() of its name (while the name
    // filter or the Name column filter is set), listKey(Ext) (while the Ext filter is set or
    // counted); empty when not needed.
    struct FilterData
    {
        const std::vector<QString> *folded = nullptr;
        const std::vector<QString> *extKeys = nullptr;
    };
    // The first `count` items of `listing`, sorted (all of them, also those not shown).
    std::vector<int> sortedItems(const PreparedListing &listing, std::size_t count) const;
    // The shown rows of `order`; counts the hidden ones and those the filters leave out.
    std::vector<int> shownRows(const PreparedListing &listing, const std::vector<int> &order,
                               qsizetype &hiddenCount, qsizetype &filteredOut, const FilterData &data) const;
    // Sorted and shown: sortedItems() into `order`, then shownRows().
    std::vector<int> sortedRows(const PreparedListing &listing, std::size_t count, std::vector<int> &order,
                                qsizetype &hiddenCount, qsizetype &filteredOut, const FilterData &data) const;
    bool needsFolded() const;
    bool needsExtKeys() const;
    // m_folded and m_extKeys for the shown listing, as far as they are needed now.
    void foldNames();
    const std::vector<QString> &extKeys() const;
    // After a filter changed: the rows again from m_order, the focus and the selection kept.
    void refilter();
    ColumnFilters othersOf(FileListColumn column) const;
    void addTickedMissing(FileListColumn column, std::vector<FilterEntry> &entries) const;
    void sortListEntries(std::vector<FilterEntry> &entries) const;
    QString formatTime(const QDateTime &utc) const;
    int rowOfItem(int item) const;
    // After m_selected changed.
    void countSelection();
    // After the rows changed: only shown items stay selected.
    void keepShownSelected();
    // Another listing: nothing is selected.
    void dropSelection();
    int itemOfRow(int row) const { return m_rows[static_cast<std::size_t>(row)]; }

    PreparedListing m_listing;
    std::vector<int> m_rows; // item index of each shown row, in sort order
    SortState m_sort;
    bool m_showHidden = false;
    int m_focusedItem = -1; // item index, not row
    // The flags of m_selected; everything but kNotSelected is selected.
    static constexpr char kNotSelected = 0;
    static constexpr char kCursorOnly = 1; // a plain click or an arrow came to it
    static constexpr char kMarked = 2;     // by the user: Space, Ctrl, Shift, all, invert, band
    std::vector<char> m_selected; // one flag per item of m_listing
    Selection m_selection;
    int m_anchorItem = -1;
    bool m_bandActive = false;
    std::vector<char> m_bandBase; // the flags the band adds to
    QList<RowRun> m_bandRuns;
    QSet<QString> m_cutNames;
    qsizetype m_hiddenCount = 0;
    NameMatcher m_nameFilter;
    qsizetype m_filteredOut = 0;
    std::vector<QString> m_folded; // NameMatcher::foldName() of each item; empty without a filter
    mutable std::vector<QString> m_extKeys; // listKey(Ext) of each item; empty until needed
    // The last list made by filterEntries() (List columns), before ticked values missing from it.
    struct EntriesCache
    {
        FileListColumn column;
        ColumnFilters others; // the filters of the other columns
        QDate today;
        QTimeZone zone;
        std::vector<FilterEntry> entries;
    };
    mutable std::optional<EntriesCache> m_entriesCache;
    std::vector<int> m_order; // all items sorted (m_rows are those of them shown)
    ColumnFilters m_columnFilters;
    FilterClock m_filterClock = FilterClock::now();
    FilterMatcher m_filterMatcher{ColumnFilters{}, m_filterClock};
    bool m_refreshing = false; // inside applyRefresh(): the views do not move the focus
    QLocale m_locale = QLocale();
    FileListTexts m_texts;
};

} // namespace duo::core
