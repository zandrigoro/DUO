#pragma once

#include "duo/core/model/target.h"
#include "duo/core/targets/target_comparer.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QString>

#include <optional>
#include <vector>

namespace duo::core {

class PaneList;

// One place in the history journal (task 018).
struct HistoryEntry
{
    Target target;
    QDateTime visited; // the last visit, UTC

    // Made from the target (makeHistoryEntry):
    QString name;        // the folder's name, as a tab shows it
    QString displayPath; // the full path with native separators
    QString key;         // the kind + the path as the disk compares it: one entry per key
    QString nameFilterKey; // NFC, case folded: the name
    QString pathFilterKey; // NFC, case folded: the display path
};

// An entry for `target`, or nothing for a target the journal does not keep (today only
// folders are kept; the key starts with the kind, so search and recursive views fit later).
std::optional<HistoryEntry> makeHistoryEntry(const TargetComparer &comparer, Target target,
                                             QDateTime visited);

// The entries of `entries` that match `text` (case-insensitive, NFC, anywhere in the display
// path), as indexes: those whose folder name matches first, then those that match only in the
// path, each group in the order of `entries` (newest first). An empty text: all.
std::vector<int> filterHistory(const std::vector<HistoryEntry> &entries, const QString &text);

// The journal of places visited in both panes (inventory section 3 "History"): one list,
// newest first, at most kLimit entries (the oldest falls off). A place is one entry: a second
// visit moves it to the top with the new time. Places are the same when their targets are
// the same for the disk (TargetComparer::pathKey: its case rule, normalized Unicode).
// What is recorded: every place a tab of either pane actually shows (PaneList::placeShown).
// It is different from back / forward, which walk the places of one tab.
// The window only shows it; saving is HistoryStore's.
class HistoryJournal : public QObject
{
    Q_OBJECT

public:
    static constexpr int kLimit = 1000;

    explicit HistoryJournal(QObject *parent = nullptr);
    // With another case rule (tests).
    explicit HistoryJournal(TargetComparer comparer, QObject *parent = nullptr);

    const TargetComparer &comparer() const { return m_comparer; }
    // Newest first.
    const std::vector<HistoryEntry> &entries() const { return m_entries; }
    int count() const { return static_cast<int>(m_entries.size()); }

    // A visit: the place goes to the top (new, or moved up with the new time). False (and no
    // notification) for a target that is not kept.
    bool record(const Target &target, QDateTime visited = QDateTime::currentDateTimeUtc());
    // Records every place `list` shows from now on.
    void recordPlacesOf(const PaneList &list);
    // Removes all entries (one notification; none when it is empty).
    void clear();
    // Entries read from the file, newest first: they go after the entries of this run (which
    // are newer), except places that are already there. The limit applies. One notification
    // when something was added.
    void mergeOlder(std::vector<HistoryEntry> older);

signals:
    // Once per real change.
    void changed();

private:
    TargetComparer m_comparer;
    std::vector<HistoryEntry> m_entries;
};

namespace json {

// The version of the history file this DUO writes.
inline constexpr int kHistoryVersion = 1;

// {"version": 1, "entries": [{"target": {...}, "visited": "<ISO time UTC>"}, ...]}
QJsonObject historyToJson(const std::vector<HistoryEntry> &entries);
// The entries of a history file, newest first. Entries that cannot be read are skipped (and
// duplicates, and those past the limit). Nothing when the object is not a history file of
// DUO (no version, entries not a list): `valid` is then false.
std::vector<HistoryEntry> historyFromJson(const QJsonObject &object,
                                          const TargetComparer &comparer, bool *valid = nullptr);

} // namespace json

// The rows of the journal popup and of the list under the address while typing: the entries
// as they were when it was made, filtered (filterHistory). One row may be selected (-1: none).
// After a filter change the first row is selected, or none when `selectFirst` is off (the list
// under the address: the typing stays in the field until ↓).
class HistoryListModel : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Role {
        PathRole = Qt::UserRole + 1, // QString: the display path
    };

    HistoryListModel(std::vector<HistoryEntry> entries, bool selectFirst,
                     QObject *parent = nullptr);

    int totalCount() const { return static_cast<int>(m_entries.size()); }
    const QString &filter() const { return m_filter; }
    void setFilter(const QString &text);

    int selectedRow() const { return m_selected; }
    // -1 clears the selection; a row out of range is ignored.
    void setSelectedRow(int row);
    // Moves the selection by `delta` rows, stopping at the first and the last row. With no
    // selection, a move down selects the first row.
    void moveSelection(int delta);

    // The entry of `row`, or nullptr for a row out of range.
    const HistoryEntry *entryAt(int row) const;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

signals:
    void selectionChanged(int row);

private:
    std::vector<HistoryEntry> m_entries;
    std::vector<int> m_rows;
    QString m_filter;
    bool m_selectFirst = true;
    int m_selected = -1;
};

} // namespace duo::core
