#pragma once

#include "duo/core/transfers/transfer_types.h"

#include <QAbstractTableModel>

namespace duo::core {

// What one file of the conflict list can be marked with.
enum class ConflictMark {
    Replace,
    Skip,
    Both,
};

// How many rows are marked, and with what.
struct ConflictMarkCounts
{
    qint64 replace = 0;
    qint64 skip = 0;
    qint64 both = 0;

    qint64 marked() const { return replace + skip + both; }
    qint64 of(ConflictMark mark) const
    {
        return mark == ConflictMark::Replace ? replace : mark == ConflictMark::Skip ? skip : both;
    }
};

KeepVersions versionsFor(ConflictMark mark);
ConflictMarkCounts countMarks(const QList<KeepVersions> &rows);

// The list behind "[20 файлів]" (task 021): every different file of a question, each with at
// most one mark (replace, skip, keep both). A row without a mark follows the button pressed on
// the card, so only the exceptions are marked. Several folders: a heading row before the files
// of each. The filter hides rows by name; hidden rows keep their marks.
class ConflictListModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column {
        NameColumn,
        IncomingColumn,
        ExistingColumn,
        ReplaceColumn,
        SkipColumn,
        BothColumn,
        ColumnCount,
    };

    // `rows`: the marks made before (empty: none).
    ConflictListModel(TransferQuestion question, QList<KeepVersions> rows, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    // The name (DisplayRole), both paths (ToolTipRole), the marks (CheckStateRole).
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    // The words of the header come from the app, one per column.
    void setHeaderTexts(const QStringList &texts) { m_headerTexts = texts; }
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    static std::optional<ConflictMark> markOf(int column);

    // The file of a row; nullptr for a folder heading.
    const TransferConflict *fileAt(int row) const;
    bool isMarked(int row, ConflictMark mark) const;
    // Marks the row; the mark it has already: clears it.
    void toggle(int row, ConflictMark mark);
    // Marks every file, hidden ones too; every file has this mark already: clears them.
    void toggleAll(ConflictMark mark);
    bool allMarked(ConflictMark mark) const;

    void setFilter(const QString &text);

    qint64 fileCount() const { return m_question.files.size(); }
    const ConflictMarkCounts &counts() const { return m_counts; }
    // One per file of the question, for ConflictAnswer; empty when nothing is marked.
    QList<KeepVersions> marks() const;

signals:
    void marksChanged();

private:
    QString nameOf(qsizetype file, const ConflictFolder &folder) const;
    void rebuild();

    TransferQuestion m_question;
    QList<KeepVersions> m_marks; // one per file
    ConflictMarkCounts m_counts;
    QStringList m_names;         // one per file: the path inside its folder
    QStringList m_headerTexts;
    QString m_filter;
    QList<qsizetype> m_shown;    // a file, or -1 - folder for a heading
};

} // namespace duo::core
