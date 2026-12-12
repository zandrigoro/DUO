#include "duo/core/list/file_list_model.h"

#include <QCollator>
#include <QDir>
#include <QHash>
#include <QMutex>
#include <QSet>

#include <algorithm>
#include <array>
#include <functional>
#include <numeric>
#include <thread>
#include <utility>

namespace duo::core {

namespace {

constexpr std::array<const char *, kFileListColumnCount> kColumnIds = {
    "name", "ext", "size", "modified", "created", "accessed", "attributes", "folder"};

// From this many items on, names are prepared on several threads.
constexpr std::size_t kParallelFrom = 10000;

QCollator makeCollator(const QLocale &locale)
{
    // Qt's collator ignores the numeric mode and the case setting for the C locale
    // (it compares code points), so "file10" would come before "file2".
    const QLocale used = locale.language() == QLocale::C ? QLocale(QLocale::English) : locale;

    // The first use of a locale's collator must not happen on two threads at once. On macOS
    // Qt's collator goes into CarbonCore, whose one-time locale setup (INIT_Locales) is not
    // thread-safe: two pane reads collating at the same time for the first time crashed
    // (task 018-fix-1). So each locale is used once here, under a lock, before any collator
    // for it is handed out; later sort keys run in parallel without a lock.
    static QMutex warmUpLock;
    static QSet<QString> warmedUp;
    {
        const QMutexLocker locker(&warmUpLock);
        if (!warmedUp.contains(used.name())) {
            QCollator first(used);
            first.setNumericMode(true);
            first.setCaseSensitivity(Qt::CaseInsensitive);
            (void)first.sortKey(QStringLiteral("a1"));
            (void)first.compare(QStringLiteral("a1"), QStringLiteral("A2"));
            warmedUp.insert(used.name());
        }
    }

    QCollator collator(used);
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    return collator;
}

// Index of the dot before the extension, or -1 when the name has no extension
// (see splitFileName).
qsizetype extensionDot(const QString &name, bool isFolder)
{
    if (isFolder)
        return -1;
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    return dot <= 0 || dot == name.size() - 1 ? -1 : dot;
}

// Sort key of one item for the current sort column. Small and flat, so that sorting
// 100,000 rows is a few milliseconds of integer comparisons.
struct RowKey
{
    qint64 primary = 0;
    int item = 0;
    int nameRank = 0;
    bool isFile = false; // folders (false) first
    bool empty = false;  // empty values (true) last
};

} // namespace

QString fileListColumnId(FileListColumn column)
{
    return QString::fromLatin1(kColumnIds[static_cast<std::size_t>(column)]);
}

std::optional<FileListColumn> fileListColumnFromId(const QString &id)
{
    for (int i = 0; i < kFileListColumnCount; ++i) {
        if (id == QLatin1String(kColumnIds[static_cast<std::size_t>(i)]))
            return static_cast<FileListColumn>(i);
    }
    return std::nullopt;
}

SplitName splitFileName(const QString &name, bool isFolder)
{
    const qsizetype dot = extensionDot(name, isFolder);
    if (dot < 0)
        return {name, {}};
    return {name.left(dot), name.mid(dot + 1)};
}

QString formatFileSize(qint64 bytes, const QLocale &locale, const FileListTexts &texts)
{
    constexpr qint64 kUnit = 1024; // DataSizeTraditionalFormat: KB, MB, ... of 1024
    if (bytes < kUnit) {
        return texts.smallSize.isEmpty()
                   ? locale.formattedDataSize(bytes, 0, QLocale::DataSizeTraditionalFormat)
                   : texts.smallSize.arg(bytes);
    }
    double scaled = static_cast<double>(bytes);
    while (scaled >= kUnit)
        scaled /= kUnit;
    const int precision = scaled < 10 ? 1 : 0;
    return locale.formattedDataSize(bytes, precision, QLocale::DataSizeTraditionalFormat);
}

QString formatAttributes(const ItemAttributes &attributes)
{
    switch (attributes.kind) {
    case ItemAttributes::Kind::Unknown:
        break;
    case ItemAttributes::Kind::Windows: {
        static constexpr std::pair<quint16, char> kLetters[] = {
            {ItemAttributes::ReadOnly, 'R'},
            {ItemAttributes::Hidden, 'H'},
            {ItemAttributes::System, 'S'},
            {ItemAttributes::Archive, 'A'},
        };
        QString text;
        for (const auto &[bit, letter] : kLetters)
            text += QLatin1Char((attributes.bits & bit) ? letter : '-');
        return text;
    }
    case ItemAttributes::Kind::Unix: {
        static constexpr char kLetters[] = "rwxrwxrwx";
        QString text;
        for (int i = 0; i < 9; ++i)
            text += QLatin1Char((attributes.bits & (0400 >> i)) ? kLetters[i] : '-');
        return text;
    }
    }
    return {};
}

PreparedListing prepareListing(QList<FolderItem> items, const QLocale &locale)
{
    // Read only through const access below: `items` may be shared with the caller, and a
    // non-const access would copy it (from several threads at once).
    const QCollator collator = makeCollator(locale);
    const std::size_t count = static_cast<std::size_t>(items.size());

    PreparedListing listing;
    listing.nameRank.resize(count);
    listing.extRank.assign(count, -1);
    listing.baseLength.resize(count);

    // Large listings are split over a few threads (each with its own collator): for 100,000
    // names this takes the preparation from about 110 ms to about 45 ms.
    const std::size_t parts =
        count < kParallelFrom ? 1 : std::clamp<std::size_t>(std::thread::hardware_concurrency(), 1, 4);
    const auto partBegin = [&](std::size_t part) { return count * part / parts; };
    const auto inParallel = [&](const std::function<void(std::size_t begin, std::size_t end)> &work) {
        std::vector<std::thread> threads;
        for (std::size_t part = 1; part < parts; ++part)
            threads.emplace_back(work, partBegin(part), partBegin(part + 1));
        work(0, partBegin(1));
        for (std::thread &thread : threads)
            thread.join();
    };

    // Names: normalized form (on macOS "й", "ї" may be stored decomposed), split into the
    // shown name and the extension, then one sort key for the shown name each, so the sort
    // compares precomputed keys instead of calling the collator every time.
    std::vector<QString> normalized(count);
    std::vector<qsizetype> normalizedDot(count);
    std::vector<std::optional<QCollatorSortKey>> keys(count);
    inParallel([&](std::size_t begin, std::size_t end) {
        const QCollator partCollator = makeCollator(locale);
        for (std::size_t i = begin; i < end; ++i) {
            const FolderItem &item = items.at(static_cast<qsizetype>(i));
            const qsizetype dot = extensionDot(item.name, item.isFolder);
            listing.baseLength[i] = dot < 0 ? item.name.size() : dot;
            normalized[i] = item.name.normalized(QString::NormalizationForm_C);
            normalizedDot[i] = extensionDot(normalized[i], item.isFolder);
            keys[i].emplace(partCollator.sortKey(
                normalizedDot[i] < 0 ? normalized[i] : normalized[i].left(normalizedDot[i])));
        }
    });

    // Extensions: few distinct values, collated once. Values the collator finds equal
    // ("JPG" and "jpg") get the same rank, so they sort together.
    std::vector<QString> exts(count);
    QStringList distinct;
    for (std::size_t i = 0; i < count; ++i) {
        if (normalizedDot[i] < 0)
            continue;
        exts[i] = normalized[i].mid(normalizedDot[i] + 1);
        distinct.append(exts[i]);
    }
    distinct.removeDuplicates();
    std::sort(distinct.begin(), distinct.end(), [&](const QString &a, const QString &b) {
        const int c = collator.compare(a, b);
        return c != 0 ? c < 0 : a < b;
    });
    QHash<QString, int> extRanks;
    int rank = -1;
    for (int i = 0; i < distinct.size(); ++i) {
        if (i == 0 || collator.compare(distinct[i - 1], distinct[i]) != 0)
            ++rank;
        extRanks.insert(distinct[i], rank);
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (!exts[i].isEmpty())
            listing.extRank[i] = extRanks.value(exts[i]);
    }

    const auto lessByName = [&](int a, int b) {
        const auto ua = static_cast<std::size_t>(a);
        const auto ub = static_cast<std::size_t>(b);
        if (const int c = keys[ua]->compare(*keys[ub]); c != 0)
            return c < 0;
        // Same shown name: by extension (none first).
        if (listing.extRank[ua] != listing.extRank[ub])
            return listing.extRank[ua] < listing.extRank[ub];
        // Equal for the collator (for example "A.txt" and "a.txt"): a fixed order anyway.
        if (const int c = normalized[ua].compare(normalized[ub]); c != 0)
            return c < 0;
        return a < b;
    };
    std::vector<int> order(count);
    std::iota(order.begin(), order.end(), 0);
    // Each part sorted on its own thread, then merged.
    inParallel([&](std::size_t begin, std::size_t end) {
        std::sort(order.begin() + static_cast<std::ptrdiff_t>(begin),
                  order.begin() + static_cast<std::ptrdiff_t>(end), lessByName);
    });
    for (std::size_t part = 1; part < parts; ++part) {
        std::inplace_merge(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(partBegin(part)),
                           order.begin() + static_cast<std::ptrdiff_t>(partBegin(part + 1)),
                           lessByName);
    }
    for (std::size_t position = 0; position < count; ++position)
        listing.nameRank[static_cast<std::size_t>(order[position])] = static_cast<int>(position);

    // Folders of search results: few distinct values, collated once, part by part (so
    // "A/B" comes before "A B"). The shown folder itself (empty) is first.
    listing.folderRank.assign(count, 0);
    QStringList folders;
    for (std::size_t i = 0; i < count; ++i) {
        const QString &folder = items.at(static_cast<qsizetype>(i)).folder;
        if (!folder.isEmpty())
            folders.append(folder);
    }
    if (!folders.isEmpty()) {
        folders.removeDuplicates();
        const auto lessFolder = [&](const QString &a, const QString &b) {
            const QStringList pa = a.split(QLatin1Char('/'));
            const QStringList pb = b.split(QLatin1Char('/'));
            for (qsizetype k = 0; k < std::min(pa.size(), pb.size()); ++k) {
                if (const int c = collator.compare(pa[k], pb[k]); c != 0)
                    return c < 0;
            }
            if (pa.size() != pb.size())
                return pa.size() < pb.size();
            return a < b;
        };
        std::sort(folders.begin(), folders.end(), lessFolder);
        QHash<QString, int> folderRanks;
        for (int i = 0; i < folders.size(); ++i)
            folderRanks.insert(folders[i], i + 1);
        for (std::size_t i = 0; i < count; ++i) {
            const QString &folder = items.at(static_cast<qsizetype>(i)).folder;
            if (!folder.isEmpty())
                listing.folderRank[i] = folderRanks.value(folder);
        }
    }

    listing.items = std::move(items);
    return listing;
}

FileListModel::FileListModel(QObject *parent)
    : QAbstractTableModel(parent)
{
}

void FileListModel::setTexts(FileListTexts texts)
{
    m_texts = std::move(texts);
    emit headerDataChanged(Qt::Horizontal, 0, kFileListColumnCount - 1);
}

void FileListModel::setListing(PreparedListing listing, const QString &focusName,
                               Qt::CaseSensitivity nameCase)
{
    const bool hadSelection = m_selection.items > 0;
    beginResetModel();
    m_listing = std::move(listing);
    m_entriesCache.reset();
    m_focusedItem = -1;
    m_folded.clear();
    m_extKeys.clear();
    foldNames();
    rebuildRows();
    if (!focusName.isEmpty())
        m_focusedItem = shownItemNamed(focusName, nameCase);
    if (m_focusedItem < 0 && !m_rows.empty())
        m_focusedItem = m_rows.front();
    dropSelection();
    endResetModel();
    if (hadSelection)
        emit selectionChanged();
}

int FileListModel::shownItemNamed(const QString &name, Qt::CaseSensitivity nameCase) const
{
    if (name.isEmpty())
        return -1;
    const QString wanted = name.normalized(QString::NormalizationForm_C);
    // As written first (the usual case, cheap for 100,000 rows), then in NFC.
    for (const int item : m_rows) {
        if (QString::compare(m_listing.items[item].name, wanted, nameCase) == 0)
            return item;
    }
    for (const int item : m_rows) {
        const QString &candidate = m_listing.items[item].name;
        if (QString::compare(candidate.normalized(QString::NormalizationForm_C), wanted, nameCase)
            == 0)
            return item;
    }
    return -1;
}

bool FileListModel::focusItemNamed(const QString &name, Qt::CaseSensitivity nameCase)
{
    const int item = shownItemNamed(name, nameCase);
    if (item < 0)
        return false;
    m_focusedItem = m_anchorItem = item;
    emit focusMoved();
    return true;
}

void FileListModel::clear()
{
    setListing({});
}

void FileListModel::setSort(const SortState &sort)
{
    if (m_sort == sort)
        return;
    beginResetModel();
    m_sort = sort;
    rebuildRows();
    endResetModel();
}

void FileListModel::setShowHidden(bool show)
{
    if (m_showHidden == show)
        return;
    m_showHidden = show;
    m_entriesCache.reset();
    refilter();
}

qsizetype FileListModel::hiddenNotShownCount() const
{
    return m_showHidden ? 0 : m_hiddenCount;
}

bool FileListModel::needsFolded() const
{
    return !m_nameFilter.isEmpty() || !m_columnFilters[FileListColumn::Name].without.isEmpty();
}

bool FileListModel::needsExtKeys() const
{
    return m_columnFilters[FileListColumn::Ext].isSet();
}

void FileListModel::foldNames()
{
    const auto count = static_cast<std::size_t>(m_listing.items.size());
    if (!needsFolded()) {
        m_folded.clear();
    } else if (m_folded.size() != count) {
        m_folded.resize(count);
        for (std::size_t i = 0; i < count; ++i)
            m_folded[i] = NameMatcher::foldName(m_listing.items.at(static_cast<qsizetype>(i)).name);
    }
    if (needsExtKeys())
        (void)extKeys();
}

const std::vector<QString> &FileListModel::extKeys() const
{
    const auto count = static_cast<std::size_t>(m_listing.items.size());
    if (m_extKeys.size() != count) {
        m_extKeys.resize(count);
        for (std::size_t i = 0; i < count; ++i)
            m_extKeys[i] = listKey(FileListColumn::Ext, m_listing.items.at(static_cast<qsizetype>(i)));
    }
    return m_extKeys;
}

void FileListModel::refilter()
{
    beginResetModel();
    foldNames();
    const FilterData data{&m_folded, needsExtKeys() ? &m_extKeys : nullptr};
    m_rows = shownRows(m_listing, m_order, m_hiddenCount, m_filteredOut, data);
    // The focused item may be left out now: then the focus goes to the first row.
    if (focusedRow() < 0)
        m_focusedItem = m_rows.empty() ? -1 : m_rows.front();
    const bool hadSelection = m_selection.items > 0;
    keepShownSelected(); // nobody deletes what he does not see
    endResetModel();
    if (hadSelection)
        emit selectionChanged();
}

void FileListModel::setNameFilter(const NameMatcher &filter)
{
    if (m_nameFilter.text() == filter.text())
        return;
    m_nameFilter = filter;
    m_entriesCache.reset();
    refilter();
}

void FileListModel::setColumnFilters(const ColumnFilters &filters, const FilterClock &clock)
{
    const bool sameDay = clock.today == m_filterClock.today && clock.zone == m_filterClock.zone;
    if (m_columnFilters == filters && sameDay)
        return;
    const bool rowsChange = m_columnFilters != filters || filters.any();
    m_columnFilters = filters;
    m_filterClock = clock;
    m_filterMatcher = FilterMatcher(filters, clock);
    if (rowsChange)
        refilter(); // else only the counts of the date groups change
}

std::vector<FileListModel::FilterEntry> FileListModel::filterEntries(FileListColumn column) const
{
    const FilterKind kind = filterKind(column);
    if (kind == FilterKind::Name)
        return {};
    const quint32 others = ~(1u << static_cast<int>(column));
    const bool useFolded = needsFolded() && m_folded.size() == static_cast<std::size_t>(m_listing.items.size());
    const bool useExt = kind == FilterKind::List && column == FileListColumn::Ext;
    const std::vector<QString> *ext = useExt || needsExtKeys() ? &extKeys() : nullptr;
    static const QString none;

    // The counts of a list do not depend on the column's own filter: a tick in a long Folder
    // list uses the counts already made.
    if (kind == FilterKind::List && m_entriesCache && m_entriesCache->column == column
        && m_entriesCache->today == m_filterClock.today && m_entriesCache->zone == m_filterClock.zone
        && m_entriesCache->others == othersOf(column)) {
        std::vector<FilterEntry> entries = m_entriesCache->entries;
        addTickedMissing(column, entries);
        return entries;
    }

    std::vector<FilterEntry> entries;
    QHash<QString, std::size_t> listIndex; // List: key -> entry
    bool windows = false;
    if (kind == FilterKind::Size || kind == FilterKind::Date) {
        const int groups = kind == FilterKind::Size ? kSizeGroupCount : kDateGroupCount;
        for (int g = 0; g < groups; ++g)
            entries.push_back({QString::number(g), {}, 0});
    } else if (kind == FilterKind::Attributes) {
        for (const quint8 bit : {HiddenAttribute, ReadOnlyAttribute, SystemAttribute})
            entries.push_back({QString::number(bit), {}, 0});
    }

    for (std::size_t i = 0; i < static_cast<std::size_t>(m_listing.items.size()); ++i) {
        const FolderItem &item = m_listing.items.at(static_cast<qsizetype>(i));
        if (!m_showHidden && item.isHidden)
            continue;
        const QString &folded = useFolded ? m_folded[i] : none;
        if (!m_nameFilter.isEmpty() && useFolded && !m_nameFilter.matchesFolded(folded))
            continue;
        const QString &extKey = ext ? (*ext)[i] : none;
        if ((m_filterMatcher.failures(item, folded, extKey) & others) != 0)
            continue;
        switch (kind) {
        case FilterKind::List: {
            const QString key = useExt ? extKey : item.folder;
            const auto found = listIndex.constFind(key);
            if (found != listIndex.cend()) {
                ++entries[*found].count;
            } else {
                QString label;
                if (useExt) {
                    const qsizetype base = m_listing.baseLength[i];
                    label = base < item.name.size() ? item.name.mid(base + 1) : QString();
                } else {
                    label = QDir::toNativeSeparators(item.folder);
                }
                listIndex.insert(key, entries.size());
                entries.push_back({key, label, 1});
            }
            break;
        }
        case FilterKind::Size: {
            const int group = FilterMatcher::sizeGroupOfItem(item);
            if (group >= 0)
                ++entries[static_cast<std::size_t>(group)].count;
            break;
        }
        case FilterKind::Date: {
            const int group = m_filterMatcher.dateGroupOfItem(item, column);
            if (group >= 0)
                ++entries[static_cast<std::size_t>(group)].count;
            break;
        }
        case FilterKind::Attributes: {
            const quint8 bits = FilterMatcher::attributesOf(item);
            for (FilterEntry &entry : entries) {
                if (bits & entry.key.toUInt())
                    ++entry.count;
            }
            break;
        }
        case FilterKind::Name:
            break;
        }
        windows = windows || item.attributes.kind == ItemAttributes::Kind::Windows;
    }

    if (kind == FilterKind::Attributes) {
        // System only where the file system has it (Windows attributes), or while it is ticked.
        if (!windows && !(m_columnFilters[column].attributes & SystemAttribute))
            entries.pop_back();
    }
    if (kind == FilterKind::List) {
        sortListEntries(entries);
        m_entriesCache = EntriesCache{column, othersOf(column), m_filterClock.today, m_filterClock.zone, entries};
        addTickedMissing(column, entries);
    }
    return entries;
}

ColumnFilters FileListModel::othersOf(FileListColumn column) const
{
    ColumnFilters others = m_columnFilters;
    others[column] = {};
    return others;
}

// A ticked value no item has any more stays in the list, with 0, so it can be unticked.
void FileListModel::addTickedMissing(FileListColumn column, std::vector<FilterEntry> &entries) const
{
    const QSet<QString> &ticked = m_columnFilters[column].ticked;
    if (ticked.isEmpty())
        return;
    QSet<QString> listed;
    listed.reserve(static_cast<qsizetype>(entries.size()));
    for (const FilterEntry &entry : entries)
        listed.insert(entry.key);
    bool missing = false;
    for (const QString &key : ticked) {
        if (!listed.contains(key)) {
            entries.push_back({key, column == FileListColumn::Folder ? QDir::toNativeSeparators(key) : key, 0});
            missing = true;
        }
    }
    if (missing)
        sortListEntries(entries);
}

void FileListModel::sortListEntries(std::vector<FilterEntry> &entries) const
{
    // One sort key per entry, so 10,000 folders of search results sort quickly (the collator
    // called on every comparison took 200 ms there).
    const QCollator collator = makeCollator(m_locale);
    std::vector<std::pair<QCollatorSortKey, std::size_t>> order;
    order.reserve(entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i)
        order.emplace_back(collator.sortKey(entries[i].label), i);
    std::sort(order.begin(), order.end(), [&entries](const auto &a, const auto &b) {
        const FilterEntry &one = entries[a.second];
        const FilterEntry &two = entries[b.second];
        if (one.key.isEmpty() != two.key.isEmpty())
            return one.key.isEmpty();
        const int compared = a.first.compare(b.first);
        return compared != 0 ? compared < 0 : one.key < two.key;
    });
    std::vector<FilterEntry> sorted;
    sorted.reserve(entries.size());
    for (const auto &entry : order)
        sorted.push_back(std::move(entries[entry.second]));
    entries = std::move(sorted);
}

FileListModel::Place FileListModel::place() const
{
    return {m_focusedItem, m_anchorItem, m_selected};
}

void FileListModel::restorePlace(Place place)
{
    const auto count = static_cast<int>(m_listing.items.size());
    if (place.selected.size() != static_cast<std::size_t>(count))
        return;
    m_selected = std::move(place.selected);
    m_anchorItem = place.anchorItem < count ? place.anchorItem : -1;
    if (place.focusedItem >= 0 && place.focusedItem < count && rowOfItem(place.focusedItem) >= 0)
        m_focusedItem = place.focusedItem;
    keepShownSelected();
    emit selectionChanged();
    emit focusMoved();
}

std::optional<NameMatcher::Part> FileListModel::matchedPart(int row) const
{
    if (m_nameFilter.isEmpty() || row < 0 || row >= rowCount())
        return std::nullopt;
    return m_nameFilter.matchedPart(itemAt(row).name);
}

int FileListModel::focusedRow() const
{
    return rowOfItem(m_focusedItem);
}

void FileListModel::setFocusedRow(int row)
{
    if (m_refreshing)
        return; // a view following the row changes; applyRefresh() sets the focus itself
    m_focusedItem = row >= 0 && row < rowCount() ? itemOfRow(row) : -1;
}

const FolderItem &FileListModel::itemAt(int row) const
{
    return m_listing.items[itemOfRow(row)];
}

void FileListModel::rebuildRows()
{
    const FilterData data{&m_folded, needsExtKeys() ? &extKeys() : nullptr};
    m_rows = sortedRows(m_listing, static_cast<std::size_t>(m_listing.items.size()), m_order, m_hiddenCount,
                        m_filteredOut, data);
}

std::vector<int> FileListModel::sortedRows(const PreparedListing &listing, std::size_t count, std::vector<int> &order,
                                           qsizetype &hiddenCount, qsizetype &filteredOut,
                                           const FilterData &data) const
{
    order = sortedItems(listing, count);
    return shownRows(listing, order, hiddenCount, filteredOut, data);
}

std::vector<int> FileListModel::sortedItems(const PreparedListing &listing, std::size_t count) const
{
    const FileListColumn column =
        fileListColumnFromId(m_sort.column).value_or(FileListColumn::Name);
    const bool ascending = m_sort.direction == SortDirection::Ascending;

    std::vector<RowKey> keys(count);
    for (std::size_t i = 0; i < count; ++i) {
        const FolderItem &item = listing.items.at(static_cast<qsizetype>(i));
        RowKey &key = keys[i];
        key.item = static_cast<int>(i);
        key.nameRank = listing.nameRank[i];
        key.isFile = !item.isFolder;
        switch (column) {
        case FileListColumn::Name:
            key.primary = key.nameRank;
            break;
        case FileListColumn::Size:
            key.empty = !item.size.has_value();
            key.primary = item.size.value_or(0);
            break;
        case FileListColumn::Ext:
            key.empty = listing.extRank[i] < 0;
            key.primary = listing.extRank[i];
            break;
        case FileListColumn::Modified:
        case FileListColumn::Created:
        case FileListColumn::Accessed: {
            const QDateTime &time = column == FileListColumn::Modified ? item.lastModifiedUtc
                                    : column == FileListColumn::Created ? item.createdUtc
                                                                        : item.lastAccessUtc;
            key.empty = !time.isValid();
            key.primary = key.empty ? 0 : time.toMSecsSinceEpoch();
            break;
        }
        case FileListColumn::Attributes:
            // The kind first (all items of one folder normally have the same), then the bits,
            // which order like the shown text.
            key.empty = item.attributes.kind == ItemAttributes::Kind::Unknown;
            key.primary = (static_cast<qint64>(item.attributes.kind) << 16) | item.attributes.bits;
            break;
        case FileListColumn::Folder:
            key.primary = i < listing.folderRank.size() ? listing.folderRank[i] : 0;
            break;
        }
    }

    std::sort(keys.begin(), keys.end(), [ascending](const RowKey &a, const RowKey &b) {
        if (a.isFile != b.isFile)
            return !a.isFile;
        if (a.empty != b.empty)
            return !a.empty;
        if (a.primary != b.primary)
            return ascending ? a.primary < b.primary : a.primary > b.primary;
        return a.nameRank < b.nameRank;
    });

    std::vector<int> order;
    order.reserve(count);
    for (const RowKey &key : keys)
        order.push_back(key.item);
    return order;
}

std::vector<int> FileListModel::shownRows(const PreparedListing &listing, const std::vector<int> &order,
                                          qsizetype &hiddenCount, qsizetype &filteredOut,
                                          const FilterData &data) const
{
    const std::size_t count = order.size();
    const bool haveFolded = data.folded && data.folded->size() >= count;
    const bool byName = !m_nameFilter.isEmpty() && haveFolded;
    const bool byColumns = m_filterMatcher.any();
    const bool haveExt = data.extKeys && data.extKeys->size() >= count;
    static const QString none;
    hiddenCount = 0;
    filteredOut = 0;
    std::vector<int> rows;
    rows.reserve(count);
    for (const int item : order) {
        const FolderItem &folderItem = listing.items.at(item);
        if (folderItem.isHidden) {
            ++hiddenCount;
            if (!m_showHidden)
                continue;
        }
        const auto i = static_cast<std::size_t>(item);
        if (byName && !m_nameFilter.matchesFolded((*data.folded)[i])) {
            ++filteredOut;
            continue;
        }
        if (byColumns
            && m_filterMatcher.failures(folderItem, haveFolded ? (*data.folded)[i] : none,
                                        haveExt ? (*data.extKeys)[i] : none)
                   != 0) {
            ++filteredOut;
            continue;
        }
        rows.push_back(item);
    }
    return rows;
}

void FileListModel::applyRefresh(PreparedListing listing, const ListingDiff &diff)
{
    if (!diff.anyChange)
        return;
    const auto oldCount = static_cast<std::size_t>(m_listing.items.size());
    const auto newCount = static_cast<std::size_t>(listing.items.size());

    // Every item gets one id in a merged listing: the new items as read, then the removed
    // ones, which stay there (with their data) until their rows are gone.
    std::vector<int> oldToMerged(oldCount, -1);
    for (std::size_t i = 0; i < newCount; ++i) {
        if (diff.previous[i] >= 0)
            oldToMerged[static_cast<std::size_t>(diff.previous[i])] = static_cast<int>(i);
    }
    PreparedListing merged = std::move(listing);
    for (std::size_t j = 0; j < oldCount; ++j) {
        if (oldToMerged[j] >= 0)
            continue;
        oldToMerged[j] = static_cast<int>(merged.items.size());
        merged.items.append(m_listing.items.at(static_cast<qsizetype>(j)));
        merged.nameRank.push_back(m_listing.nameRank[j]);
        merged.extRank.push_back(m_listing.extRank[j]);
        merged.baseLength.push_back(m_listing.baseLength[j]);
        merged.folderRank.push_back(j < m_listing.folderRank.size() ? m_listing.folderRank[j] : 0);
    }
    // The folded names of the new items, while the name filter is set: the kept ones from
    // before (same name), the others folded now. (The removed ones are never shown.)
    std::vector<QString> mergedFolded;
    if (needsFolded()) {
        mergedFolded.resize(newCount);
        for (std::size_t i = 0; i < newCount; ++i) {
            const FolderItem &item = merged.items.at(static_cast<qsizetype>(i));
            const int old = diff.previous[i];
            const bool reuse = old >= 0 && static_cast<std::size_t>(old) < m_folded.size()
                               && m_listing.items.at(old).name == item.name;
            mergedFolded[i] = reuse ? m_folded[static_cast<std::size_t>(old)] : NameMatcher::foldName(item.name);
        }
    }
    const std::size_t mergedCount = static_cast<std::size_t>(merged.items.size());

    std::vector<int> before(m_rows.size());
    for (std::size_t r = 0; r < m_rows.size(); ++r)
        before[r] = oldToMerged[static_cast<std::size_t>(m_rows[r])];
    const int focusedBefore = focusedRow();

    // The selection follows the items; the removed ones are not selected any more.
    const auto movedFlags = [&](const std::vector<char> &flags) {
        std::vector<char> moved(mergedCount, 0);
        for (std::size_t i = 0; i < newCount && !flags.empty(); ++i) {
            if (diff.previous[i] >= 0)
                moved[i] = flags[static_cast<std::size_t>(diff.previous[i])];
        }
        return moved;
    };
    const bool hadSelection = m_selection.items > 0;
    std::vector<char> selected = movedFlags(m_selected);
    if (m_bandActive) {
        m_bandBase = movedFlags(m_bandBase);
        m_bandBase.resize(newCount);
        m_bandRuns.clear(); // rows of before
    }
    if (m_anchorItem >= 0)
        m_anchorItem = oldToMerged[static_cast<std::size_t>(m_anchorItem)];
    if (m_anchorItem >= static_cast<int>(newCount))
        m_anchorItem = -1;

    std::vector<QString> mergedExt;
    if (needsExtKeys()) {
        mergedExt.resize(newCount);
        for (std::size_t i = 0; i < newCount; ++i)
            mergedExt[i] = listKey(FileListColumn::Ext, merged.items.at(static_cast<qsizetype>(i)));
    }

    qsizetype hiddenCount = 0;
    qsizetype filteredOut = 0;
    std::vector<int> order;
    std::vector<int> after =
        sortedRows(merged, newCount, order, hiddenCount, filteredOut, FilterData{&mergedFolded, &mergedExt});

    std::vector<char> inBefore(mergedCount, 0);
    std::vector<char> inAfter(mergedCount, 0);
    for (const int id : before)
        inBefore[static_cast<std::size_t>(id)] = 1;
    for (const int id : after)
        inAfter[static_cast<std::size_t>(id)] = 1;

    // The focus after the change: the same item, else the next remaining one below it, else
    // the one above, else the first row.
    int focusId = -1;
    if (focusedBefore >= 0) {
        for (int r = focusedBefore; r < static_cast<int>(before.size()) && focusId < 0; ++r) {
            if (inAfter[static_cast<std::size_t>(before[static_cast<std::size_t>(r)])])
                focusId = before[static_cast<std::size_t>(r)];
        }
        for (int r = focusedBefore - 1; r >= 0 && focusId < 0; --r) {
            if (inAfter[static_cast<std::size_t>(before[static_cast<std::size_t>(r)])])
                focusId = before[static_cast<std::size_t>(r)];
        }
    }
    if (focusId < 0 && !after.empty())
        focusId = after.front();

    // Row signals while the remaining rows keep their order and the changes come in a few
    // runs (each run costs the views a pass over their rows); else one layout change.
    bool sameOrder = true;
    {
        std::size_t a = 0;
        for (const int id : before) {
            if (!inAfter[static_cast<std::size_t>(id)])
                continue;
            while (a < after.size() && !inBefore[static_cast<std::size_t>(after[a])])
                ++a;
            if (a == after.size() || after[a] != id) {
                sameOrder = false;
                break;
            }
            ++a;
        }
    }
    int runs = 0;
    for (std::size_t r = 0; r < before.size(); ++r) {
        if (!inAfter[static_cast<std::size_t>(before[r])]
            && (r == 0 || inAfter[static_cast<std::size_t>(before[r - 1])]))
            ++runs;
    }
    for (std::size_t r = 0; r < after.size(); ++r) {
        if (!inBefore[static_cast<std::size_t>(after[r])]
            && (r == 0 || inBefore[static_cast<std::size_t>(after[r - 1])]))
            ++runs;
    }
    constexpr int kMaxRowRuns = 32;

    m_refreshing = true;
    if (sameOrder && runs <= kMaxRowRuns) {
        m_listing = std::move(merged);
        m_entriesCache.reset();
        m_selected = std::move(selected);
        m_rows = std::move(before);
        // Removals, last run first.
        int i = static_cast<int>(m_rows.size()) - 1;
        while (i >= 0) {
            if (inAfter[static_cast<std::size_t>(m_rows[static_cast<std::size_t>(i)])]) {
                --i;
                continue;
            }
            const int last = i;
            while (i >= 0 && !inAfter[static_cast<std::size_t>(m_rows[static_cast<std::size_t>(i)])])
                --i;
            const int first = i + 1;
            beginRemoveRows({}, first, last);
            m_rows.erase(m_rows.begin() + first, m_rows.begin() + last + 1);
            endRemoveRows();
        }
        // Insertions: the remaining rows are in the order of `after`.
        std::size_t k = 0;
        while (k < after.size()) {
            if (inBefore[static_cast<std::size_t>(after[k])]) {
                ++k;
                continue;
            }
            const std::size_t start = k;
            while (k < after.size() && !inBefore[static_cast<std::size_t>(after[k])])
                ++k;
            beginInsertRows({}, static_cast<int>(start), static_cast<int>(k) - 1);
            m_rows.insert(m_rows.begin() + static_cast<std::ptrdiff_t>(start),
                          after.begin() + static_cast<std::ptrdiff_t>(start),
                          after.begin() + static_cast<std::ptrdiff_t>(k));
            endInsertRows();
        }
        // No row shows a removed item any more.
        m_listing.items.resize(static_cast<qsizetype>(newCount));
        m_listing.nameRank.resize(newCount);
        m_listing.extRank.resize(newCount);
        m_listing.baseLength.resize(newCount);
        m_listing.folderRank.resize(newCount);
    } else {
        emit layoutAboutToBeChanged({}, QAbstractItemModel::VerticalSortHint);
        std::vector<int> rowOf(mergedCount, -1);
        for (std::size_t r = 0; r < after.size(); ++r)
            rowOf[static_cast<std::size_t>(after[r])] = static_cast<int>(r);
        const QModelIndexList from = persistentIndexList();
        merged.items.resize(static_cast<qsizetype>(newCount));
        merged.nameRank.resize(newCount);
        merged.extRank.resize(newCount);
        merged.baseLength.resize(newCount);
        merged.folderRank.resize(newCount);
        m_listing = std::move(merged);
        m_entriesCache.reset();
        m_selected = std::move(selected);
        m_rows = std::move(after);
        QModelIndexList to;
        to.reserve(from.size());
        for (const QModelIndex &index : from) {
            const int row = index.row() >= 0 && index.row() < static_cast<int>(before.size())
                                ? rowOf[static_cast<std::size_t>(before[static_cast<std::size_t>(index.row())])]
                                : -1;
            to.append(row >= 0 ? createIndex(row, index.column()) : QModelIndex());
        }
        changePersistentIndexList(from, to);
        emit layoutChanged({}, QAbstractItemModel::VerticalSortHint);
    }
    m_hiddenCount = hiddenCount;
    m_filteredOut = filteredOut;
    m_folded = std::move(mergedFolded);
    m_extKeys = std::move(mergedExt);
    m_order = std::move(order);
    m_focusedItem = focusId >= 0 && static_cast<std::size_t>(focusId) < newCount ? focusId : -1;
    m_selected.resize(newCount);
    keepShownSelected();

    // Changed items that stay: their cells.
    int runStart = -1;
    const auto flush = [&](int end) {
        if (runStart >= 0)
            emit dataChanged(index(runStart, 0), index(end - 1, kFileListColumnCount - 1));
        runStart = -1;
    };
    for (int r = 0; r < static_cast<int>(m_rows.size()); ++r) {
        const auto id = static_cast<std::size_t>(m_rows[static_cast<std::size_t>(r)]);
        const bool changed = inBefore[id] && diff.changed[id];
        if (changed && runStart < 0)
            runStart = r;
        else if (!changed)
            flush(r);
    }
    flush(static_cast<int>(m_rows.size()));
    m_refreshing = false;
    emit refreshed();
    if (hadSelection)
        emit selectionChanged();
}

int FileListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

int FileListModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : kFileListColumnCount;
}

QVariant FileListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount())
        return {};
    const int itemIndex = itemOfRow(index.row());
    const FolderItem &item = m_listing.items[itemIndex];
    const auto column = static_cast<FileListColumn>(index.column());
    const qsizetype baseLength = m_listing.baseLength[static_cast<std::size_t>(itemIndex)];

    switch (role) {
    case Qt::DisplayRole:
        switch (column) {
        case FileListColumn::Name:
            return item.name.left(baseLength);
        case FileListColumn::Ext:
            return item.name.mid(baseLength + 1);
        case FileListColumn::Size:
            return item.size ? formatFileSize(*item.size, m_locale, m_texts) : QString();
        case FileListColumn::Modified:
            return formatTime(item.lastModifiedUtc);
        case FileListColumn::Created:
            return formatTime(item.createdUtc);
        case FileListColumn::Accessed:
            return formatTime(item.lastAccessUtc);
        case FileListColumn::Attributes:
            return formatAttributes(item.attributes);
        case FileListColumn::Folder:
            return QDir::toNativeSeparators(item.folder);
        }
        break;
    case RawValueRole:
        switch (column) {
        case FileListColumn::Name:
            return item.name.left(baseLength);
        case FileListColumn::Ext:
            return item.name.mid(baseLength + 1);
        case FileListColumn::Size:
            return item.size ? QVariant(*item.size) : QVariant();
        case FileListColumn::Modified:
            return item.lastModifiedUtc;
        case FileListColumn::Created:
            return item.createdUtc;
        case FileListColumn::Accessed:
            return item.lastAccessUtc;
        case FileListColumn::Attributes:
            return formatAttributes(item.attributes);
        case FileListColumn::Folder:
            return QDir::toNativeSeparators(item.folder);
        }
        break;
    case Qt::ToolTipRole:
        if (column == FileListColumn::Size && item.size) {
            const QString exact = m_locale.toString(*item.size);
            return m_texts.exactSizeTooltip.isEmpty() ? exact
                                                      : m_texts.exactSizeTooltip.arg(exact);
        }
        break;
    case Qt::TextAlignmentRole:
        if (column == FileListColumn::Size)
            return QVariant::fromValue(Qt::AlignRight | Qt::AlignVCenter);
        break;
    case FullNameRole:
        return item.name;
    case IsFolderRole:
        return item.isFolder;
    case IsHiddenRole:
        return item.isHidden;
    case RelativePathRole:
        return item.relativePath();
    default:
        break;
    }
    return {};
}

QString FileListModel::formatTime(const QDateTime &utc) const
{
    if (!utc.isValid())
        return {};
    const QDateTime local = utc.toLocalTime();
    QString format = m_locale.dateTimeFormat(QLocale::ShortFormat);
    const bool twelve = format.contains(u'a', Qt::CaseInsensitive);
    const auto hour = format.indexOf(u'h', Qt::CaseInsensitive);
    if (hour >= 0 && format.mid(hour, 2) != QString(2, format.at(hour))) {
        if (!twelve)
            format.insert(hour, format.at(hour));
        else if (local.time().hour() % 12 >= 1 && local.time().hour() % 12 <= 9)
            format.insert(hour, QChar(0x2007));
    }
    return m_locale.toString(local, format);
}

QVariant FileListModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || section < 0 || section >= kFileListColumnCount)
        return {};
    if (role == Qt::DisplayRole)
        return section < m_texts.headers.size() ? m_texts.headers[section] : QString();
    if (role == Qt::TextAlignmentRole && section == static_cast<int>(FileListColumn::Size))
        return QVariant::fromValue(Qt::AlignRight | Qt::AlignVCenter);
    return {};
}

} // namespace duo::core
