#include "duo/core/transfers/conflict_list_model.h"

#include <QDir>
#include <QFileInfo>

namespace duo::core {

KeepVersions versionsFor(ConflictMark mark)
{
    KeepVersions versions;
    versions.incoming = mark != ConflictMark::Skip;
    versions.existing = mark != ConflictMark::Replace;
    return versions;
}

ConflictMarkCounts countMarks(const QList<KeepVersions> &rows)
{
    ConflictMarkCounts counts;
    for (const KeepVersions &row : rows) {
        if (row.incoming && row.existing)
            ++counts.both;
        else if (row.incoming)
            ++counts.replace;
        else if (row.existing)
            ++counts.skip;
    }
    return counts;
}

ConflictListModel::ConflictListModel(TransferQuestion question, QList<KeepVersions> rows, QObject *parent)
    : QAbstractTableModel(parent)
    , m_question(std::move(question))
    , m_marks(std::move(rows))
{
    m_marks.resize(m_question.files.size());
    m_counts = countMarks(m_marks);
    m_names.resize(m_question.files.size());
    for (const ConflictFolder &folder : std::as_const(m_question.folders)) {
        for (qsizetype i = folder.firstFile; i < folder.firstFile + folder.fileCount; ++i)
            m_names[i] = nameOf(i, folder);
    }
    rebuild();
}

QString ConflictListModel::nameOf(qsizetype file, const ConflictFolder &folder) const
{
    // "sub/a.txt" for a file deeper in the folder, so equal names are told apart.
    const QString path = m_question.files[file].targetPath;
    const QString inside = QDir(folder.targetPath).relativeFilePath(path);
    return inside.startsWith(QLatin1String("..")) ? QFileInfo(path).fileName()
                                                   : QDir::toNativeSeparators(inside);
}

void ConflictListModel::rebuild()
{
    const QString filter = m_filter.normalized(QString::NormalizationForm_C);
    m_shown.clear();
    for (qsizetype f = 0; f < m_question.folders.size(); ++f) {
        const ConflictFolder &folder = m_question.folders[f];
        bool heading = m_question.folders.size() > 1;
        for (qsizetype i = folder.firstFile; i < folder.firstFile + folder.fileCount; ++i) {
            if (!filter.isEmpty()
                && !m_names[i].normalized(QString::NormalizationForm_C).contains(filter, Qt::CaseInsensitive))
                continue;
            if (heading)
                m_shown.append(-1 - f);
            heading = false;
            m_shown.append(i);
        }
    }
}

void ConflictListModel::setFilter(const QString &text)
{
    if (m_filter == text)
        return;
    beginResetModel();
    m_filter = text;
    rebuild();
    endResetModel();
}

int ConflictListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_shown.size());
}

int ConflictListModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

std::optional<ConflictMark> ConflictListModel::markOf(int column)
{
    switch (column) {
    case ReplaceColumn:
        return ConflictMark::Replace;
    case SkipColumn:
        return ConflictMark::Skip;
    case BothColumn:
        return ConflictMark::Both;
    default:
        return std::nullopt;
    }
}

const TransferConflict *ConflictListModel::fileAt(int row) const
{
    const qsizetype file = m_shown.value(row, -1);
    return file < 0 ? nullptr : &m_question.files.at(file);
}

bool ConflictListModel::isMarked(int row, ConflictMark mark) const
{
    const qsizetype file = m_shown.value(row, -1);
    return file >= 0 && m_marks.at(file) == versionsFor(mark);
}

QVariant ConflictListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_shown.size())
        return {};
    const qsizetype entry = m_shown.at(index.row());
    if (entry < 0) { // the heading of a folder
        if (index.column() != NameColumn)
            return {};
        const QString path = m_question.folders.at(-1 - entry).targetPath;
        if (role == Qt::DisplayRole) {
            const QString name = QFileInfo(path).fileName();
            return name.isEmpty() ? QDir::toNativeSeparators(path) : name;
        }
        return role == Qt::ToolTipRole ? QVariant(QDir::toNativeSeparators(path)) : QVariant();
    }
    if (const auto mark = markOf(index.column())) {
        if (role == Qt::CheckStateRole)
            return isMarked(index.row(), *mark) ? Qt::Checked : Qt::Unchecked;
        return {};
    }
    const TransferConflict &file = m_question.files.at(entry);
    if (role == Qt::DisplayRole && index.column() == NameColumn)
        return m_names.at(entry);
    if (role == Qt::ToolTipRole) {
        const QString in = QDir::toNativeSeparators(file.source);
        const QString there = QDir::toNativeSeparators(file.targetPath);
        if (index.column() == NameColumn)
            return QString(in + QLatin1Char('\n') + there);
        return index.column() == IncomingColumn ? in : there;
    }
    return {};
}

QVariant ConflictListModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    return orientation == Qt::Horizontal && role == Qt::DisplayRole ? QVariant(m_headerTexts.value(section))
                                                                    : QVariant();
}

bool ConflictListModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    const auto mark = markOf(index.column());
    if (role != Qt::CheckStateRole || !mark || !fileAt(index.row()))
        return false;
    if (isMarked(index.row(), *mark) != (value.toInt() == Qt::Checked))
        toggle(index.row(), *mark);
    return true;
}

Qt::ItemFlags ConflictListModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;
    if (!fileAt(index.row()))
        return Qt::ItemIsEnabled;
    Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemNeverHasChildren;
    if (markOf(index.column()))
        flags |= Qt::ItemIsUserCheckable;
    return flags;
}

void ConflictListModel::toggle(int row, ConflictMark mark)
{
    const qsizetype file = m_shown.value(row, -1);
    if (file < 0)
        return;
    const auto add = [this](const KeepVersions &versions, int by) {
        if (!versions.marked())
            return;
        (versions.incoming ? (versions.existing ? m_counts.both : m_counts.replace) : m_counts.skip) += by;
    };
    const KeepVersions wanted = versionsFor(mark);
    const KeepVersions before = m_marks.at(file);
    m_marks[file] = before == wanted ? KeepVersions() : wanted;
    add(before, -1);
    add(m_marks.at(file), 1);
    emit dataChanged(index(row, ReplaceColumn), index(row, BothColumn), {Qt::CheckStateRole});
    emit marksChanged();
}

void ConflictListModel::toggleAll(ConflictMark mark)
{
    m_marks.fill(allMarked(mark) ? KeepVersions() : versionsFor(mark));
    m_counts = countMarks(m_marks);
    if (!m_shown.isEmpty())
        emit dataChanged(index(0, ReplaceColumn), index(rowCount() - 1, BothColumn), {Qt::CheckStateRole});
    emit marksChanged();
}

bool ConflictListModel::allMarked(ConflictMark mark) const
{
    return !m_marks.isEmpty() && m_counts.of(mark) == m_marks.size();
}

QList<KeepVersions> ConflictListModel::marks() const
{
    return m_counts.marked() > 0 ? m_marks : QList<KeepVersions>();
}

} // namespace duo::core
