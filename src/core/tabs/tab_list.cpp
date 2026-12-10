#include "duo/core/tabs/tab_list.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace duo::core {

namespace {

QString filterKey(const QString &text)
{
    return text.normalized(QString::NormalizationForm_C).toCaseFolded();
}

} // namespace

QString tabFolderPath(const Tab &tab)
{
    const FolderTarget *folder = tab.target().as<FolderTarget>();
    return folder ? folder->path : QString();
}

QString tabTitle(const Tab &tab)
{
    return folderTitle(tabFolderPath(tab));
}

QString folderTitle(const QString &path)
{
    if (path.isEmpty())
        return {};
    const QString clean = QDir::cleanPath(path);
    // A drive root: "C:/" -> "C:".
    if (clean.size() <= 3 && clean.size() >= 2 && clean[1] == QLatin1Char(':'))
        return clean.left(2);
    const QString name = QFileInfo(clean).fileName();
    return name.isEmpty() ? QDir::toNativeSeparators(clean) : name;
}

QString tabDisplayPath(const Tab &tab)
{
    return QDir::toNativeSeparators(tabFolderPath(tab));
}

TabListModel::TabListModel(const WindowLayoutState &state, PaneSide side, QObject *parent)
    : QAbstractListModel(parent)
{
    const std::vector<Tab> &tabs = state.tabs(side);
    const int active = state.activeTabIndex(side);
    m_entries.reserve(tabs.size());
    for (std::size_t i = 0; i < tabs.size(); ++i) {
        Entry entry;
        entry.title = tabTitle(tabs[i]);
        entry.path = tabDisplayPath(tabs[i]);
        entry.key = filterKey(entry.title);
        entry.active = static_cast<int>(i) == active;
        m_entries.push_back(std::move(entry));
    }
    applyFilter();
}

void TabListModel::applyFilter()
{
    m_rows.clear();
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        if (m_filterKey.isEmpty() || m_entries[i].key.contains(m_filterKey))
            m_rows.push_back(static_cast<int>(i));
    }
    m_selected = m_rows.empty() ? -1 : 0;
    if (m_filterKey.isEmpty()) {
        for (std::size_t row = 0; row < m_rows.size(); ++row) {
            if (m_entries[static_cast<std::size_t>(m_rows[row])].active)
                m_selected = static_cast<int>(row);
        }
    }
}

void TabListModel::setFilter(const QString &text)
{
    if (text == m_filter)
        return;
    m_filter = text;
    const QString key = filterKey(text);
    if (key == m_filterKey)
        return;
    m_filterKey = key;
    beginResetModel();
    applyFilter();
    endResetModel();
    emit selectionChanged(m_selected);
}

void TabListModel::setSelectedRow(int row)
{
    if (row < 0 || row >= rowCount() || row == m_selected)
        return;
    m_selected = row;
    emit selectionChanged(m_selected);
}

void TabListModel::moveSelection(int delta)
{
    if (m_rows.empty())
        return;
    setSelectedRow(std::clamp(m_selected + delta, 0, rowCount() - 1));
}

int TabListModel::tabIndexAt(int row) const
{
    if (row < 0 || row >= rowCount())
        return -1;
    return m_rows[static_cast<std::size_t>(row)];
}

int TabListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant TabListModel::data(const QModelIndex &index, int role) const
{
    const int tab = tabIndexAt(index.row());
    if (!index.isValid() || tab < 0)
        return {};
    const Entry &entry = m_entries[static_cast<std::size_t>(tab)];
    switch (role) {
    case Qt::DisplayRole:
        return entry.title;
    case Qt::ToolTipRole:
    case PathRole:
        return entry.path;
    case IsActiveRole:
        return entry.active;
    case TabIndexRole:
        return tab;
    default:
        return {};
    }
}

} // namespace duo::core
