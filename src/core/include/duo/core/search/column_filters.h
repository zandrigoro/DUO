#pragma once

#include "duo/core/folders/folder_item.h"
#include "duo/core/list/file_list_column.h"
#include "duo/core/search/name_matcher.h"

#include <QDate>
#include <QSet>
#include <QString>
#include <QTimeZone>

#include <array>
#include <optional>

namespace duo::core {

// Filters by column (task 036): the "Filters" menu of the search row narrows the list by any
// column, in a folder and in search results alike. One filter per column; an item is shown
// when it passes every filter that is set (and the name filter of the search field).

// What kind of options a column's filter has. The menu is built from the column list with it,
// so a column added later gets its row by itself (and a kind here).
enum class FilterKind {
    Name,       // "Does not contain" (the "contains" text is the search field)
    List,       // check boxes of the values in the list (Ext, Folder)
    Size,       // ready groups and an own range
    Date,       // ready groups by calendar day and an own range of days
    Attributes, // check boxes: hidden, read-only, system (Windows)
};
FilterKind filterKind(FileListColumn column);

// The ready groups of sizes, with no gaps (1 KB = 1024 B, as the Size column shows): empty
// (0 B), under 100 KB, 100 KB – 1 MB, 1 – 100 MB, 100 MB – 1 GB, over 1 GB.
inline constexpr int kSizeGroupCount = 6;
// The group of a size, 0 … kSizeGroupCount - 1.
int sizeGroupOf(qint64 bytes);
// The lower end of a group in bytes (0 for the first two).
qint64 sizeGroupStart(int group);

// The ready groups of dates, by calendar days in local time: today, yesterday, 2–7 days ago,
// 8–30 days ago, 1–12 months ago (31–365 days), over a year ago. A time after today counts as
// today.
inline constexpr int kDateGroupCount = 6;
// The group of a day `daysAgo` days before today (0 = today; less than 0: today too).
int dateGroupOf(qint64 daysAgo);
// The fewest days ago of a group (0, 1, 2, 8, 31, 366).
int dateGroupFirstDay(int group);

enum class SizeUnit { Bytes, KB, MB, GB };
qint64 sizeUnitBytes(SizeUnit unit);

// A number the user typed for a size: digits with a comma or a dot ("1,5", "0.25", "900"),
// spaces around ignored. Empty when it is not such a number or is below 0.
std::optional<double> parseFilterNumber(const QString &text);

// One end of an own size range: the number as typed (parsed) and its unit.
struct SizeBound
{
    double amount = 0;
    SizeUnit unit = SizeUnit::MB;

    qint64 bytes() const;
    bool operator==(const SizeBound &) const = default;
};

// The attributes of the Attributes filter.
enum AttributeFilterBit : quint8 {
    HiddenAttribute = 1,   // FolderItem::isHidden (Windows: the hidden flag; elsewhere a leading dot)
    ReadOnlyAttribute = 2, // Windows: the read-only flag; elsewhere the owner may not write
    SystemAttribute = 4,   // Windows only: the system flag
};

// The filter of one column. Which fields count depends on the column's kind.
struct ColumnFilter
{
    // Name: names that match this text are left out (NameMatcher rules: contains, any case,
    // wildcards for the whole name).
    QString without;
    // List: the ticked values, by listKey(). An item passes when its value is ticked.
    QSet<QString> ticked;
    // Attributes: AttributeFilterBit flags; an item passes when it has any of them.
    quint8 attributes = 0;
    // Size, Date: bit i = ready group i ticked; an item passes when it is in a ticked group.
    quint8 groups = 0;
    // Size: the own range, both ends included; either may be missing.
    std::optional<SizeBound> sizeFrom;
    std::optional<SizeBound> sizeTo;
    // Date: the own range of days (local time), both days included; either may be missing.
    std::optional<QDate> dateFrom;
    std::optional<QDate> dateTo;

    bool isSet() const;
    bool operator==(const ColumnFilter &) const = default;
};

// The filters of a tab, one per column.
struct ColumnFilters
{
    std::array<ColumnFilter, kFileListColumnCount> columns{};

    const ColumnFilter &operator[](FileListColumn column) const
    {
        return columns[static_cast<std::size_t>(column)];
    }
    ColumnFilter &operator[](FileListColumn column) { return columns[static_cast<std::size_t>(column)]; }
    // How many columns have a filter set.
    int count() const;
    bool any() const { return count() > 0; }
    bool operator==(const ColumnFilters &) const = default;
};

// The value of a List column that a tick stands for: Ext, the extension in NFC and case folded
// ("JPG" and "jpg" are one entry; empty = no extension); Folder, FolderItem::folder as it is
// (empty = the folder the search started in).
QString listKey(FileListColumn column, const FolderItem &item);

// "Today" for the date groups: the day and the time zone the days are counted in.
struct FilterClock
{
    QDate today;
    QTimeZone zone;

    // The system's local time now.
    static FilterClock now();
};

// The filters made ready to test many items: thread-safe to use (const).
class FilterMatcher
{
public:
    FilterMatcher() = default;
    FilterMatcher(const ColumnFilters &filters, const FilterClock &clock);

    // Columns with a filter set, as bits (bit = column number).
    quint32 activeColumns() const { return m_active; }
    bool any() const { return m_active != 0; }

    // The columns whose filter `item` does not pass, as bits. `foldedName`: NameMatcher::foldName()
    // of its name (needed while the Name filter is set); `extKey`: listKey(Ext) (needed while
    // the Ext filter is set).
    quint32 failures(const FolderItem &item, const QString &foldedName, const QString &extKey) const;

    // The size group of an item for the Size filter (files only), -1 for a folder or an
    // unknown size; the date group of its time in `column` (Modified, Created, Accessed), -1
    // when the file system does not know that time.
    static int sizeGroupOfItem(const FolderItem &item);
    int dateGroupOfItem(const FolderItem &item, FileListColumn column) const;
    // The attributes of an item as AttributeFilterBit flags.
    static quint8 attributesOf(const FolderItem &item);

private:
    struct DateRule
    {
        quint8 groups = 0;
        qint64 from = 0; // msecs since the epoch, included; 0 = no lower end
        qint64 until = 0; // msecs since the epoch, not included; 0 = no upper end
        bool hasFrom = false;
        bool hasUntil = false;
    };

    ColumnFilters m_filters;
    quint32 m_active = 0;
    NameMatcher m_without;
    qint64 m_sizeFrom = -1; // -1 = no end
    qint64 m_sizeTo = -1;
    std::array<DateRule, 3> m_dates{}; // Modified, Created, Accessed
    // The lower end of each date group but the last (the start of its oldest day), msecs since
    // the epoch.
    std::array<qint64, kDateGroupCount - 1> m_groupStart{};
};

} // namespace duo::core
