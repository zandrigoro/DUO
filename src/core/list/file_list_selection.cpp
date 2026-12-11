// The selection of FileListModel (task 023). One flag per item, not per row and not as ranges
// of rows: it costs the same however scattered the selection is, and a sort does not touch it.

#include "duo/core/list/file_list_model.h"

#include <QSet>

#include <algorithm>
#include <utility>

namespace duo::core {

bool FileListModel::isRowSelected(int row) const
{
    return row >= 0 && row < rowCount() && m_selected[static_cast<std::size_t>(itemOfRow(row))];
}

void FileListModel::setCutNames(const QSet<QString> &names)
{
    if (m_cutNames == names)
        return;
    m_cutNames = names;
    emit cutChanged();
}

bool FileListModel::isRowCut(int row) const
{
    return !m_cutNames.isEmpty() && row >= 0 && row < rowCount() && m_cutNames.contains(itemAt(row).relativePath());
}

void FileListModel::selectRow(int row, SelectMode mode)
{
    if (row < 0 || row >= rowCount())
        return;
    const int item = itemOfRow(row);
    const auto flag = static_cast<std::size_t>(item);
    m_focusedItem = item;
    switch (mode) {
    case SelectMode::Only:
        std::fill(m_selected.begin(), m_selected.end(), kNotSelected);
        m_selected[flag] = kCursorOnly;
        m_anchorItem = item;
        break;
    case SelectMode::Toggle:
        m_selected[flag] = m_selected[flag] ? kNotSelected : kMarked;
        m_anchorItem = item;
        break;
    case SelectMode::Range:
    case SelectMode::AddRange: {
        if (mode == SelectMode::Range)
            std::fill(m_selected.begin(), m_selected.end(), kNotSelected);
        const int anchor = rowOfItem(m_anchorItem);
        const auto [first, last] = std::minmax(anchor < 0 ? row : anchor, row);
        for (int r = first; r <= last; ++r)
            m_selected[static_cast<std::size_t>(itemOfRow(r))] = kMarked;
        break;
    }
    }
    countSelection();
    emit selectionChanged();
}

void FileListModel::toggleFocusedRow()
{
    const int row = focusedRow();
    if (row < 0)
        return;
    const auto flag = static_cast<std::size_t>(itemOfRow(row));
    m_selected[flag] = m_selected[flag] == kMarked ? kNotSelected : kMarked;
    m_anchorItem = itemOfRow(row);
    m_focusedItem = itemOfRow(std::min(row + 1, rowCount() - 1));
    countSelection();
    emit selectionChanged();
}

void FileListModel::selectAllRows()
{
    for (const int item : m_rows)
        m_selected[static_cast<std::size_t>(item)] = kMarked;
    countSelection();
    emit selectionChanged();
}

void FileListModel::invertSelection()
{
    for (const int item : m_rows) {
        char &flag = m_selected[static_cast<std::size_t>(item)];
        flag = flag ? kNotSelected : kMarked;
    }
    countSelection();
    emit selectionChanged();
}

void FileListModel::clearSelection()
{
    if (m_selection.items == 0)
        return;
    std::fill(m_selected.begin(), m_selected.end(), kNotSelected);
    countSelection();
    emit selectionChanged();
}

int FileListModel::selectNames(const QStringList &names, Qt::CaseSensitivity nameCase)
{
    const auto key = [nameCase](const QString &name) {
        const QString normalized = name.normalized(QString::NormalizationForm_C);
        return nameCase == Qt::CaseInsensitive ? normalized.toCaseFolded() : normalized;
    };
    QSet<QString> wanted;
    wanted.reserve(names.size());
    for (const QString &name : names)
        wanted.insert(key(name));
    std::vector<int> found;
    for (const int item : m_rows) {
        if (wanted.contains(key(m_listing.items.at(item).relativePath())))
            found.push_back(item);
    }
    if (found.empty())
        return 0;
    std::fill(m_selected.begin(), m_selected.end(), kNotSelected);
    for (const int item : found)
        m_selected[static_cast<std::size_t>(item)] = kCursorOnly;
    m_focusedItem = m_anchorItem = found.front();
    countSelection();
    emit selectionChanged();
    return static_cast<int>(found.size());
}

void FileListModel::beginBand(bool keepSelection)
{
    if (!keepSelection)
        clearSelection();
    m_bandBase = m_selected;
    m_bandRuns.clear();
    m_bandActive = true;
}

void FileListModel::setBandRows(const QList<RowRun> &runs)
{
    if (!m_bandActive || runs == m_bandRuns)
        return;
    m_bandRuns = runs;
    m_selected = m_bandBase;
    for (const RowRun &run : runs) {
        for (int row = std::max(run.first, 0); row <= std::min(run.second, rowCount() - 1); ++row)
            m_selected[static_cast<std::size_t>(itemOfRow(row))] = kMarked;
    }
    countSelection();
    emit selectionChanged();
}

void FileListModel::endBand()
{
    if (!m_bandActive)
        return;
    m_bandActive = false;
    // The keyboard goes on from what the band took.
    const bool took = !m_bandRuns.isEmpty() && m_bandRuns.first().first < rowCount();
    if (took)
        m_focusedItem = m_anchorItem = itemOfRow(m_bandRuns.first().first);
    m_bandRuns.clear();
    m_bandBase.clear();
    if (took)
        emit selectionChanged();
}

QStringList FileListModel::namesToActOn() const
{
    QStringList names;
    names.reserve(std::max(m_selection.items, 1));
    if (m_selection.items == 0) {
        if (focusedRow() >= 0)
            names << m_listing.items.at(m_focusedItem).relativePath();
        return names;
    }
    for (const int item : m_rows) {
        if (m_selected[static_cast<std::size_t>(item)])
            names << m_listing.items.at(item).relativePath();
    }
    return names;
}

int FileListModel::rowOfItem(int item) const
{
    if (item < 0)
        return -1;
    const auto it = std::find(m_rows.begin(), m_rows.end(), item);
    return it == m_rows.end() ? -1 : static_cast<int>(it - m_rows.begin());
}

void FileListModel::countSelection()
{
    m_selection = {};
    for (std::size_t i = 0; i < m_selected.size(); ++i) {
        if (!m_selected[i])
            continue;
        const FolderItem &item = m_listing.items.at(static_cast<qsizetype>(i));
        ++m_selection.items;
        if (item.isFolder)
            ++m_selection.folders;
        else
            m_selection.bytes += item.size.value_or(0);
    }
}

void FileListModel::keepShownSelected()
{
    std::vector<char> shown(static_cast<std::size_t>(m_listing.items.size()), 0);
    for (const int item : m_rows)
        shown[static_cast<std::size_t>(item)] = 1;
    for (std::size_t i = 0; i < m_selected.size(); ++i) {
        if (!shown[i])
            m_selected[i] = kNotSelected;
    }
    if (m_anchorItem < 0 || !shown[static_cast<std::size_t>(m_anchorItem)])
        m_anchorItem = m_focusedItem;
    countSelection();
}

void FileListModel::dropSelection()
{
    m_selected.assign(static_cast<std::size_t>(m_listing.items.size()), 0);
    m_anchorItem = m_focusedItem;
    m_selection = {};
    m_bandActive = false;
    m_bandRuns.clear();
    m_bandBase.clear();
}

} // namespace duo::core
