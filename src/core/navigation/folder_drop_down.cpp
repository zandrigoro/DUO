#include "duo/core/navigation/folder_drop_down.h"

#include "duo/core/list/file_list_model.h"
#include "duo/core/platform/path_case.h"

#include <QThreadPool>

#include <algorithm>

namespace duo::core {

namespace {

QString filterKey(const QString &text)
{
    return text.normalized(QString::NormalizationForm_C).toCaseFolded();
}

QString joinPath(const QString &folder, const QString &name)
{
    return folder.endsWith(QLatin1Char('/')) ? folder + name : folder + QLatin1Char('/') + name;
}

// Runs on a worker thread.
FolderDropDown::Read prepareRead(const FolderReadResult &result, const QString &markedName,
                                 Qt::CaseSensitivity cs, const QLocale &locale)
{
    FolderDropDown::Read read;
    if (!result.isAvailable()) {
        read.unavailable = result.reason();
        return read;
    }
    QList<FolderItem> folders;
    for (const FolderItem &item : result.itemList()) {
        if (item.isFolder)
            folders.append(item);
    }
    const PreparedListing prepared = prepareListing(std::move(folders), locale);
    std::vector<int> order(static_cast<std::size_t>(prepared.items.size()));
    for (std::size_t i = 0; i < order.size(); ++i)
        order[static_cast<std::size_t>(prepared.nameRank[i])] = static_cast<int>(i);

    const QString marked = markedName.normalized(QString::NormalizationForm_C);
    bool markedFound = false;
    read.entries.reserve(order.size());
    for (const int i : order) {
        const FolderItem &item = prepared.items[i];
        FolderDropDown::Entry entry{item.name, filterKey(item.name), item.isHidden, false};
        if (!markedFound && !marked.isEmpty()
            && QString::compare(item.name.normalized(QString::NormalizationForm_C), marked, cs)
                   == 0) {
            entry.marked = true;
            markedFound = true;
        }
        read.entries.push_back(std::move(entry));
    }
    return read;
}

} // namespace

FolderDropDown::FolderDropDown(const FolderSourceRegistry &registry, ListSettings &settings,
                               QObject *parent)
    : QAbstractListModel(parent), m_registry(registry), m_settings(settings)
{
    connect(&m_watcher, &QFutureWatcher<Read>::finished, this, &FolderDropDown::onRead);
    connect(&m_settings, &ListSettings::showHiddenChanged, this, [this] {
        if (m_status != Status::Ready)
            return;
        beginResetModel();
        rebuildVisible();
        applyFilter();
        endResetModel();
        emit selectionChanged(m_selected);
    });
}

FolderDropDown::~FolderDropDown()
{
    m_future.cancel();
}

void FolderDropDown::open(const QString &folderPath, const QString &markedName)
{
    m_future.cancel();
    m_watcher.setFuture({});
    beginResetModel();
    m_folderPath = folderPath;
    m_entries.clear();
    m_visible.clear();
    m_rows.clear();
    m_filter.clear();
    m_filterKey.clear();
    m_selected = -1;
    m_reason.reset();
    m_status = Status::Reading;
    endResetModel();

    m_source = m_registry.open(FolderTarget{folderPath});
    if (!m_source) {
        m_status = Status::Unavailable;
        m_reason = UnavailableReason::NotFound;
        emit statusChanged();
        return;
    }
    m_future = m_source->read().then(
        QThreadPool::globalInstance(),
        [markedName, cs = platform::defaultPathCaseSensitivity(folderPath),
         locale = m_collationLocale](FolderReadResult result) {
            return prepareRead(result, markedName, cs, locale);
        });
    m_watcher.setFuture(m_future);
}

void FolderDropDown::onRead()
{
    QFuture<Read> future = m_watcher.future();
    if (m_status != Status::Reading || future.isCanceled() || future.resultCount() == 0)
        return;
    Read read = future.takeResult();
    future = {};
    m_watcher.setFuture({});
    m_future = {};
    m_source.reset();

    beginResetModel();
    if (read.unavailable) {
        m_status = Status::Unavailable;
        m_reason = read.unavailable;
    } else {
        m_status = Status::Ready;
        m_entries = std::move(read.entries);
        rebuildVisible();
        applyFilter();
    }
    endResetModel();
    emit statusChanged();
    emit selectionChanged(m_selected);
}

void FolderDropDown::rebuildVisible()
{
    const bool showHidden = m_settings.showHidden();
    m_visible.clear();
    m_visible.reserve(m_entries.size());
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        if (showHidden || !m_entries[i].hidden)
            m_visible.push_back(static_cast<int>(i));
    }
}

void FolderDropDown::applyFilter()
{
    if (m_filterKey.isEmpty()) {
        m_rows = m_visible;
    } else {
        m_rows.clear();
        for (const int i : m_visible) {
            if (m_entries[static_cast<std::size_t>(i)].key.contains(m_filterKey))
                m_rows.push_back(i);
        }
    }
    if (m_rows.empty()) {
        m_selected = -1;
    } else if (m_filterKey.isEmpty()) {
        const int marked = markedRow();
        m_selected = marked >= 0 ? marked : 0;
    } else {
        m_selected = 0; // the first match
    }
}

void FolderDropDown::setFilter(const QString &text)
{
    if (text == m_filter)
        return;
    m_filter = text;
    const QString key = filterKey(text);
    if (key == m_filterKey)
        return;
    m_filterKey = key;
    if (m_status != Status::Ready)
        return;
    beginResetModel();
    applyFilter();
    endResetModel();
    emit selectionChanged(m_selected);
}

void FolderDropDown::setSelectedRow(int row)
{
    if (row < 0 || row >= rowCount() || row == m_selected)
        return;
    m_selected = row;
    emit selectionChanged(m_selected);
}

void FolderDropDown::moveSelection(int delta)
{
    if (m_rows.empty())
        return;
    const int last = rowCount() - 1;
    setSelectedRow(std::clamp(m_selected < 0 ? 0 : m_selected + delta, 0, last));
}

int FolderDropDown::markedRow() const
{
    for (std::size_t row = 0; row < m_rows.size(); ++row) {
        if (m_entries[static_cast<std::size_t>(m_rows[row])].marked)
            return static_cast<int>(row);
    }
    return -1;
}

QString FolderDropDown::nameAt(int row) const
{
    if (row < 0 || row >= rowCount())
        return {};
    return m_entries[static_cast<std::size_t>(m_rows[static_cast<std::size_t>(row)])].name;
}

QString FolderDropDown::pathAt(int row) const
{
    const QString name = nameAt(row);
    return name.isEmpty() ? QString() : joinPath(m_folderPath, name);
}

int FolderDropDown::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant FolderDropDown::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount())
        return {};
    const Entry &entry =
        m_entries[static_cast<std::size_t>(m_rows[static_cast<std::size_t>(index.row())])];
    switch (role) {
    case Qt::DisplayRole:
        return entry.name;
    case PathRole:
        return joinPath(m_folderPath, entry.name);
    case IsMarkedRole:
        return entry.marked;
    default:
        return {};
    }
}

} // namespace duo::core
