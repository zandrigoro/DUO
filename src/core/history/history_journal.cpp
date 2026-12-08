#include "duo/core/history/history_journal.h"

#include "duo/core/list/pane_list.h"
#include "duo/core/model/model_json.h"
#include "duo/core/tabs/tab_list.h"

#include <QDir>
#include <QJsonArray>
#include <QSet>

#include <algorithm>
#include <utility>

namespace duo::core {

namespace {

QString filterKey(const QString &text)
{
    return text.normalized(QString::NormalizationForm_C).toCaseFolded();
}

} // namespace

std::optional<HistoryEntry> makeHistoryEntry(const TargetComparer &comparer, Target target,
                                             QDateTime visited)
{
    const FolderTarget *folder = target.as<FolderTarget>();
    if (!folder || folder->path.isEmpty())
        return std::nullopt;
    const QString path = folder->path;
    HistoryEntry entry{std::move(target), visited.toUTC(), {}, {}, {}, {}, {}};
    entry.name = folderTitle(path);
    entry.displayPath = QDir::toNativeSeparators(QDir::cleanPath(path));
    entry.key = QStringLiteral("folder:") + comparer.pathKey(path);
    entry.nameFilterKey = filterKey(entry.name);
    entry.pathFilterKey = filterKey(entry.displayPath);
    return entry;
}

std::vector<int> filterHistory(const std::vector<HistoryEntry> &entries, const QString &text)
{
    std::vector<int> rows;
    // Typed with either separator: compared with the display path's own.
    const QString key = filterKey(QDir::toNativeSeparators(text));
    if (key.isEmpty()) {
        rows.resize(entries.size());
        for (std::size_t i = 0; i < entries.size(); ++i)
            rows[i] = static_cast<int>(i);
        return rows;
    }
    std::vector<int> pathOnly;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const HistoryEntry &entry = entries[i];
        if (entry.nameFilterKey.contains(key))
            rows.push_back(static_cast<int>(i));
        else if (entry.pathFilterKey.contains(key))
            pathOnly.push_back(static_cast<int>(i));
    }
    rows.insert(rows.end(), pathOnly.begin(), pathOnly.end());
    return rows;
}

// --- HistoryJournal --------------------------------------------------------------------------

HistoryJournal::HistoryJournal(QObject *parent)
    : HistoryJournal(TargetComparer::standard(), parent)
{
}

HistoryJournal::HistoryJournal(TargetComparer comparer, QObject *parent)
    : QObject(parent)
    , m_comparer(std::move(comparer))
{
}

bool HistoryJournal::record(const Target &target, QDateTime visited)
{
    std::optional<HistoryEntry> entry = makeHistoryEntry(m_comparer, target, std::move(visited));
    if (!entry)
        return false;
    const auto found = std::find_if(m_entries.begin(), m_entries.end(),
                                    [&](const HistoryEntry &e) { return e.key == entry->key; });
    if (found != m_entries.end())
        m_entries.erase(found); // moved to the top, with the new time and spelling
    m_entries.insert(m_entries.begin(), std::move(*entry));
    if (m_entries.size() > static_cast<std::size_t>(kLimit))
        m_entries.pop_back(); // the oldest falls off
    emit changed();
    return true;
}

void HistoryJournal::recordPlacesOf(const PaneList &list)
{
    connect(&list, &PaneList::placeShown, this, [this](const Target &target) { record(target); });
}

void HistoryJournal::clear()
{
    if (m_entries.empty())
        return;
    m_entries.clear();
    emit changed();
}

void HistoryJournal::mergeOlder(std::vector<HistoryEntry> older)
{
    QSet<QString> keys;
    keys.reserve(static_cast<qsizetype>(m_entries.size()));
    for (const HistoryEntry &entry : m_entries)
        keys.insert(entry.key);
    bool added = false;
    for (HistoryEntry &entry : older) {
        if (m_entries.size() >= static_cast<std::size_t>(kLimit))
            break;
        if (keys.contains(entry.key))
            continue;
        keys.insert(entry.key);
        m_entries.push_back(std::move(entry));
        added = true;
    }
    if (added)
        emit changed();
}

// --- JSON ------------------------------------------------------------------------------------

namespace json {

QJsonObject historyToJson(const std::vector<HistoryEntry> &entries)
{
    QJsonArray list;
    for (const HistoryEntry &entry : entries) {
        list.append(QJsonObject{
            {QLatin1StringView("target"), toJson(entry.target)},
            {QLatin1StringView("visited"), entry.visited.toString(Qt::ISODateWithMs)},
        });
    }
    return QJsonObject{
        {QLatin1StringView("version"), kHistoryVersion},
        {QLatin1StringView("entries"), list},
    };
}

std::vector<HistoryEntry> historyFromJson(const QJsonObject &object,
                                          const TargetComparer &comparer, bool *valid)
{
    std::vector<HistoryEntry> entries;
    const QJsonValue version = object.value(QLatin1StringView("version"));
    const QJsonValue list = object.value(QLatin1StringView("entries"));
    const bool ours = version.isDouble() && version.toInt() >= 1 && list.isArray();
    if (valid)
        *valid = ours;
    if (!ours)
        return entries;
    QSet<QString> keys;
    for (const QJsonValue &value : list.toArray()) {
        if (entries.size() >= static_cast<std::size_t>(HistoryJournal::kLimit))
            break;
        const QJsonObject o = value.toObject();
        std::optional<Target> target = targetFromJson(o.value(QLatin1StringView("target")).toObject());
        if (!target)
            continue;
        QDateTime visited = QDateTime::fromString(o.value(QLatin1StringView("visited")).toString(),
                                                  Qt::ISODateWithMs);
        std::optional<HistoryEntry> entry =
            makeHistoryEntry(comparer, std::move(*target), std::move(visited));
        if (!entry || keys.contains(entry->key))
            continue;
        keys.insert(entry->key);
        entries.push_back(std::move(*entry));
    }
    return entries;
}

} // namespace json

// --- HistoryListModel ------------------------------------------------------------------------

HistoryListModel::HistoryListModel(std::vector<HistoryEntry> entries, bool selectFirst,
                                   QObject *parent)
    : QAbstractListModel(parent)
    , m_entries(std::move(entries))
    , m_selectFirst(selectFirst)
{
    m_rows = filterHistory(m_entries, {});
    m_selected = m_selectFirst && !m_rows.empty() ? 0 : -1;
}

void HistoryListModel::setFilter(const QString &text)
{
    if (text == m_filter)
        return;
    m_filter = text;
    std::vector<int> rows = filterHistory(m_entries, text);
    const bool same = rows == m_rows;
    if (!same) {
        beginResetModel();
        m_rows = std::move(rows);
        endResetModel();
    }
    const int selected = m_selectFirst && !m_rows.empty() ? 0 : -1;
    if (!same || selected != m_selected) {
        m_selected = selected;
        emit selectionChanged(m_selected);
    }
}

void HistoryListModel::setSelectedRow(int row)
{
    if (row < -1 || row >= rowCount() || row == m_selected)
        return;
    m_selected = row;
    emit selectionChanged(m_selected);
}

void HistoryListModel::moveSelection(int delta)
{
    if (m_rows.empty())
        return;
    if (m_selected < 0) {
        if (delta > 0)
            setSelectedRow(0);
        return;
    }
    setSelectedRow(std::clamp(m_selected + delta, 0, rowCount() - 1));
}

const HistoryEntry *HistoryListModel::entryAt(int row) const
{
    if (row < 0 || row >= rowCount())
        return nullptr;
    return &m_entries[static_cast<std::size_t>(m_rows[static_cast<std::size_t>(row)])];
}

int HistoryListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant HistoryListModel::data(const QModelIndex &index, int role) const
{
    const HistoryEntry *entry = index.isValid() ? entryAt(index.row()) : nullptr;
    if (!entry)
        return {};
    switch (role) {
    case Qt::DisplayRole:
        return entry->name;
    case Qt::ToolTipRole:
    case PathRole:
        return entry->displayPath;
    default:
        return {};
    }
}

} // namespace duo::core
