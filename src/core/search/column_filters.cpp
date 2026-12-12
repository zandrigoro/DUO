#include "duo/core/search/column_filters.h"

#include <QDateTime>
#include <QLocale>

#include <cmath>
#include <limits>

namespace duo::core {

namespace {

constexpr qint64 kKB = 1024;
constexpr qint64 kMB = kKB * 1024;
constexpr qint64 kGB = kMB * 1024;

// The lower ends of the size groups 1 … 5 (group 0 is exactly 0 B).
constexpr std::array<qint64, kSizeGroupCount> kSizeStarts = {0, 1, 100 * kKB, kMB, 100 * kMB, kGB};

// The fewest and the most days ago of each date group (the last has no most).
constexpr std::array<int, kDateGroupCount> kFirstDay = {0, 1, 2, 8, 31, 366};
constexpr std::array<int, kDateGroupCount - 1> kLastDay = {0, 1, 7, 30, 365};

constexpr std::array<FileListColumn, 3> kDateColumns = {FileListColumn::Modified, FileListColumn::Created,
                                                        FileListColumn::Accessed};

const QDateTime &timeOf(const FolderItem &item, FileListColumn column)
{
    switch (column) {
    case FileListColumn::Created:
        return item.createdUtc;
    case FileListColumn::Accessed:
        return item.lastAccessUtc;
    default:
        return item.lastModifiedUtc;
    }
}

qint64 startOfDay(const QDate &day, const QTimeZone &zone)
{
    return QDateTime(day, QTime(0, 0), zone).toMSecsSinceEpoch();
}

} // namespace

FilterKind filterKind(FileListColumn column)
{
    switch (column) {
    case FileListColumn::Name:
        return FilterKind::Name;
    case FileListColumn::Ext:
    case FileListColumn::Folder:
        return FilterKind::List;
    case FileListColumn::Size:
        return FilterKind::Size;
    case FileListColumn::Modified:
    case FileListColumn::Created:
    case FileListColumn::Accessed:
        return FilterKind::Date;
    case FileListColumn::Attributes:
        return FilterKind::Attributes;
    }
    return FilterKind::Name;
}

int sizeGroupOf(qint64 bytes)
{
    for (int group = kSizeGroupCount - 1; group > 0; --group) {
        if (bytes >= kSizeStarts[static_cast<std::size_t>(group)])
            return group;
    }
    return 0;
}

qint64 sizeGroupStart(int group)
{
    return group <= 0 || group >= kSizeGroupCount ? 0 : kSizeStarts[static_cast<std::size_t>(group)];
}

int dateGroupOf(qint64 daysAgo)
{
    for (int group = 0; group < kDateGroupCount - 1; ++group) {
        if (daysAgo <= kLastDay[static_cast<std::size_t>(group)])
            return group;
    }
    return kDateGroupCount - 1;
}

int dateGroupFirstDay(int group)
{
    return group < 0 || group >= kDateGroupCount ? 0 : kFirstDay[static_cast<std::size_t>(group)];
}

qint64 sizeUnitBytes(SizeUnit unit)
{
    switch (unit) {
    case SizeUnit::Bytes:
        return 1;
    case SizeUnit::KB:
        return kKB;
    case SizeUnit::MB:
        return kMB;
    case SizeUnit::GB:
        return kGB;
    }
    return 1;
}

std::optional<double> parseFilterNumber(const QString &text)
{
    QString number = text.trimmed();
    if (number.isEmpty())
        return std::nullopt;
    number.replace(QLatin1Char(','), QLatin1Char('.'));
    for (const QChar c : number) {
        if (!c.isDigit() && c != QLatin1Char('.'))
            return std::nullopt; // no signs, no exponents, no letters
    }
    bool ok = false;
    const double value = QLocale::c().toDouble(number, &ok);
    if (!ok || !std::isfinite(value) || value < 0)
        return std::nullopt;
    return value;
}

qint64 SizeBound::bytes() const
{
    const double value = std::round(amount * static_cast<double>(sizeUnitBytes(unit)));
    if (value >= static_cast<double>(std::numeric_limits<qint64>::max()))
        return std::numeric_limits<qint64>::max();
    return static_cast<qint64>(value);
}

bool ColumnFilter::isSet() const
{
    return !without.isEmpty() || !ticked.isEmpty() || attributes != 0 || groups != 0 || sizeFrom || sizeTo
           || dateFrom || dateTo;
}

int ColumnFilters::count() const
{
    int set = 0;
    for (const ColumnFilter &filter : columns)
        set += filter.isSet() ? 1 : 0;
    return set;
}

QString listKey(FileListColumn column, const FolderItem &item)
{
    if (column == FileListColumn::Folder)
        return item.folder;
    if (item.isFolder)
        return {};
    const qsizetype dot = item.name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot == item.name.size() - 1)
        return {}; // as splitFileName: "file.", ".gitignore" and "file" have none
    return NameMatcher::foldName(item.name.mid(dot + 1));
}

FilterClock FilterClock::now()
{
    const QDateTime now = QDateTime::currentDateTime();
    return {now.date(), QTimeZone::systemTimeZone()};
}

FilterMatcher::FilterMatcher(const ColumnFilters &filters, const FilterClock &clock)
    : m_filters(filters)
{
    for (int c = 0; c < kFileListColumnCount; ++c) {
        if (filters.columns[static_cast<std::size_t>(c)].isSet())
            m_active |= 1u << c;
    }
    m_without = NameMatcher(filters[FileListColumn::Name].without);
    const ColumnFilter &size = filters[FileListColumn::Size];
    m_sizeFrom = size.sizeFrom ? size.sizeFrom->bytes() : -1;
    m_sizeTo = size.sizeTo ? size.sizeTo->bytes() : -1;

    for (int g = 0; g < kDateGroupCount - 1; ++g)
        m_groupStart[static_cast<std::size_t>(g)] =
            startOfDay(clock.today.addDays(-kLastDay[static_cast<std::size_t>(g)]), clock.zone);
    for (std::size_t i = 0; i < kDateColumns.size(); ++i) {
        const ColumnFilter &date = filters[kDateColumns[i]];
        DateRule &rule = m_dates[i];
        rule.groups = date.groups;
        if (date.dateFrom && date.dateFrom->isValid()) {
            rule.hasFrom = true;
            rule.from = startOfDay(*date.dateFrom, clock.zone);
        }
        if (date.dateTo && date.dateTo->isValid()) {
            rule.hasUntil = true;
            rule.until = startOfDay(date.dateTo->addDays(1), clock.zone);
        }
    }
}

int FilterMatcher::sizeGroupOfItem(const FolderItem &item)
{
    if (item.isFolder || !item.size)
        return -1;
    return sizeGroupOf(*item.size);
}

int FilterMatcher::dateGroupOfItem(const FolderItem &item, FileListColumn column) const
{
    const QDateTime &time = timeOf(item, column);
    if (!time.isValid())
        return -1;
    const qint64 msecs = time.toMSecsSinceEpoch();
    for (int g = 0; g < kDateGroupCount - 1; ++g) {
        if (msecs >= m_groupStart[static_cast<std::size_t>(g)])
            return g;
    }
    return kDateGroupCount - 1;
}

quint8 FilterMatcher::attributesOf(const FolderItem &item)
{
    quint8 bits = item.isHidden ? HiddenAttribute : 0;
    switch (item.attributes.kind) {
    case ItemAttributes::Kind::Windows:
        if (item.attributes.bits & ItemAttributes::ReadOnly)
            bits |= ReadOnlyAttribute;
        if (item.attributes.bits & ItemAttributes::System)
            bits |= SystemAttribute;
        break;
    case ItemAttributes::Kind::Unix:
        if (!(item.attributes.bits & 0200))
            bits |= ReadOnlyAttribute; // the owner may not write
        break;
    case ItemAttributes::Kind::Unknown:
        break;
    }
    return bits;
}

quint32 FilterMatcher::failures(const FolderItem &item, const QString &foldedName, const QString &extKey) const
{
    if (m_active == 0)
        return 0;
    quint32 failed = 0;
    const auto bit = [](FileListColumn column) { return 1u << static_cast<int>(column); };

    if ((m_active & bit(FileListColumn::Name)) && m_without.matchesFolded(foldedName))
        failed |= bit(FileListColumn::Name);
    if ((m_active & bit(FileListColumn::Ext)) && !m_filters[FileListColumn::Ext].ticked.contains(extKey))
        failed |= bit(FileListColumn::Ext);
    if ((m_active & bit(FileListColumn::Folder)) && !m_filters[FileListColumn::Folder].ticked.contains(item.folder))
        failed |= bit(FileListColumn::Folder);
    if ((m_active & bit(FileListColumn::Attributes))
        && (attributesOf(item) & m_filters[FileListColumn::Attributes].attributes) == 0)
        failed |= bit(FileListColumn::Attributes);
    if (m_active & bit(FileListColumn::Size)) {
        // Files only: folders have no size in the list.
        const int group = sizeGroupOfItem(item);
        const quint8 groups = m_filters[FileListColumn::Size].groups;
        if (group < 0 || (groups != 0 && !(groups & (1u << group))) || (m_sizeFrom >= 0 && *item.size < m_sizeFrom)
            || (m_sizeTo >= 0 && *item.size > m_sizeTo))
            failed |= bit(FileListColumn::Size);
    }
    for (std::size_t i = 0; i < kDateColumns.size(); ++i) {
        const FileListColumn column = kDateColumns[i];
        if (!(m_active & bit(column)))
            continue;
        const DateRule &rule = m_dates[i];
        const QDateTime &time = timeOf(item, column);
        if (!time.isValid()) {
            failed |= bit(column); // the file system does not keep this time
            continue;
        }
        const qint64 msecs = time.toMSecsSinceEpoch();
        if ((rule.hasFrom && msecs < rule.from) || (rule.hasUntil && msecs >= rule.until)) {
            failed |= bit(column);
            continue;
        }
        if (rule.groups != 0 && !(rule.groups & (1u << dateGroupOfItem(item, column))))
            failed |= bit(column);
    }
    return failed;
}

} // namespace duo::core
