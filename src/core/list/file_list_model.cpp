#include "duo/core/list/file_list_model.h"

#include <QCollator>
#include <QHash>

#include <algorithm>
#include <array>
#include <functional>
#include <numeric>
#include <thread>
#include <utility>

namespace duo::core {

namespace {

constexpr std::array<const char *, kFileListColumnCount> kColumnIds = {"name", "size", "type",
                                                                         "modified"};

// From this many items on, names are prepared on several threads.
constexpr std::size_t kParallelFrom = 10000;

QCollator makeCollator(const QLocale &locale)
{
    // Qt's collator ignores the numeric mode and the case setting for the C locale
    // (it compares code points), so "file10" would come before "file2".
    QCollator collator(locale.language() == QLocale::C ? QLocale(QLocale::English) : locale);
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    return collator;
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

QString fileTypeOf(const QString &name)
{
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot == name.size() - 1)
        return {};
    return name.mid(dot + 1).toUpper();
}

QString formatFileSize(qint64 bytes, const QLocale &locale, const FileListTexts &texts)
{
    constexpr qint64 kUnit = 1024; // DataSizeTraditionalFormat: KB, MB, ... of 1024
    if (bytes < kUnit) {
        return texts.smallSize ? texts.smallSize(static_cast<int>(bytes))
                               : locale.formattedDataSize(bytes, 0,
                                                          QLocale::DataSizeTraditionalFormat);
    }
    double scaled = static_cast<double>(bytes);
    while (scaled >= kUnit)
        scaled /= kUnit;
    const int precision = scaled < 10 ? 1 : 0;
    return locale.formattedDataSize(bytes, precision, QLocale::DataSizeTraditionalFormat);
}

PreparedListing prepareListing(QList<FolderItem> items, const QLocale &locale)
{
    // Read only through const access below: `items` may be shared with the caller, and a
    // non-const access would copy it (from several threads at once).
    const QCollator collator = makeCollator(locale);
    const std::size_t count = static_cast<std::size_t>(items.size());

    PreparedListing listing;
    listing.nameRank.resize(count);
    listing.typeRank.assign(count, -1);
    listing.types.reserve(items.size());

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

    // Names: normalized form (on macOS "й", "ї" may be stored decomposed), then one sort key
    // each, so the sort compares precomputed keys instead of calling the collator every time.
    std::vector<QString> normalized(count);
    std::vector<std::optional<QCollatorSortKey>> keys(count);
    inParallel([&](std::size_t begin, std::size_t end) {
        const QCollator partCollator = makeCollator(locale);
        for (std::size_t i = begin; i < end; ++i) {
            normalized[i] = items.at(static_cast<qsizetype>(i)).name.normalized(
                QString::NormalizationForm_C);
            keys[i].emplace(partCollator.sortKey(normalized[i]));
        }
    });

    const auto lessByName = [&](int a, int b) {
        const auto ua = static_cast<std::size_t>(a);
        const auto ub = static_cast<std::size_t>(b);
        if (const int c = keys[ua]->compare(*keys[ub]); c != 0)
            return c < 0;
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
    for (std::size_t rank = 0; rank < count; ++rank)
        listing.nameRank[static_cast<std::size_t>(order[rank])] = static_cast<int>(rank);

    // Types: few distinct values, collated once.
    QStringList distinct;
    for (const FolderItem &item : std::as_const(items)) {
        listing.types.append(item.isFolder ? QString() : fileTypeOf(item.name));
        if (!listing.types.back().isEmpty())
            distinct.append(listing.types.back());
    }
    distinct.removeDuplicates();
    std::sort(distinct.begin(), distinct.end(), [&](const QString &a, const QString &b) {
        const int c = collator.compare(a, b);
        return c != 0 ? c < 0 : a < b;
    });
    QHash<QString, int> typeRanks;
    for (int i = 0; i < distinct.size(); ++i)
        typeRanks.insert(distinct[i], i);
    for (std::size_t i = 0; i < count; ++i) {
        const QString &type = listing.types.at(static_cast<qsizetype>(i));
        if (!type.isEmpty())
            listing.typeRank[i] = typeRanks.value(type);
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

void FileListModel::setListing(PreparedListing listing)
{
    beginResetModel();
    m_listing = std::move(listing);
    m_focusedItem = -1;
    rebuildRows();
    if (!m_rows.empty())
        m_focusedItem = m_rows.front();
    endResetModel();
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
    beginResetModel();
    m_showHidden = show;
    rebuildRows();
    // The focused item may be hidden now: then the focus goes to the first row.
    if (focusedRow() < 0)
        m_focusedItem = m_rows.empty() ? -1 : m_rows.front();
    endResetModel();
}

qsizetype FileListModel::hiddenNotShownCount() const
{
    return m_showHidden ? 0 : m_hiddenCount;
}

int FileListModel::focusedRow() const
{
    if (m_focusedItem < 0)
        return -1;
    const auto it = std::find(m_rows.begin(), m_rows.end(), m_focusedItem);
    return it == m_rows.end() ? -1 : static_cast<int>(it - m_rows.begin());
}

void FileListModel::setFocusedRow(int row)
{
    m_focusedItem = row >= 0 && row < rowCount() ? itemOfRow(row) : -1;
}

const FolderItem &FileListModel::itemAt(int row) const
{
    return m_listing.items[itemOfRow(row)];
}

void FileListModel::rebuildRows()
{
    const std::size_t count = static_cast<std::size_t>(m_listing.items.size());
    const FileListColumn column =
        fileListColumnFromId(m_sort.column).value_or(FileListColumn::Name);
    const bool ascending = m_sort.direction == SortDirection::Ascending;

    std::vector<RowKey> keys(count);
    m_hiddenCount = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const FolderItem &item = m_listing.items.at(static_cast<qsizetype>(i));
        RowKey &key = keys[i];
        key.item = static_cast<int>(i);
        key.nameRank = m_listing.nameRank[i];
        key.isFile = !item.isFolder;
        switch (column) {
        case FileListColumn::Name:
            key.primary = key.nameRank;
            break;
        case FileListColumn::Size:
            key.empty = !item.size.has_value();
            key.primary = item.size.value_or(0);
            break;
        case FileListColumn::Type:
            key.empty = m_listing.typeRank[i] < 0;
            key.primary = m_listing.typeRank[i];
            break;
        case FileListColumn::Modified:
            key.empty = !item.lastModifiedUtc.isValid();
            key.primary = key.empty ? 0 : item.lastModifiedUtc.toMSecsSinceEpoch();
            break;
        }
        if (item.isHidden)
            ++m_hiddenCount;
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

    m_rows.clear();
    m_rows.reserve(count);
    for (const RowKey &key : keys) {
        if (m_showHidden || !m_listing.items.at(key.item).isHidden)
            m_rows.push_back(key.item);
    }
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

    switch (role) {
    case Qt::DisplayRole:
        switch (column) {
        case FileListColumn::Name:
            return item.name;
        case FileListColumn::Size:
            return item.size ? formatFileSize(*item.size, m_locale, m_texts) : QString();
        case FileListColumn::Type: {
            if (item.isFolder)
                return m_texts.folderType;
            const QString &type = m_listing.types[itemIndex];
            return type.isEmpty() ? m_texts.fileType : type;
        }
        case FileListColumn::Modified:
            return item.lastModifiedUtc.isValid()
                       ? m_locale.toString(item.lastModifiedUtc.toLocalTime(),
                                           QLocale::ShortFormat)
                       : QString();
        }
        break;
    case RawValueRole:
        switch (column) {
        case FileListColumn::Name:
            return item.name;
        case FileListColumn::Size:
            return item.size ? QVariant(*item.size) : QVariant();
        case FileListColumn::Type:
            return m_listing.types[itemIndex];
        case FileListColumn::Modified:
            return item.lastModifiedUtc;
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
    case IsFolderRole:
        return item.isFolder;
    case IsHiddenRole:
        return item.isHidden;
    default:
        break;
    }
    return {};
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
