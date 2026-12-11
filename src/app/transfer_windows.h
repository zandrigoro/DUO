#pragma once

#include <QDialog>

#include "duo/core/layout/window_layout_state.h"
#include "duo/core/transfers/conflict_list_model.h"
#include "duo/core/transfers/transfer_types.h"

class QLabel;
class QLineEdit;
class QListView;
class QPushButton;
class QTableView;
class QTreeView;

namespace duo::app {

// The windows the transfers panel opens (task 021): separate, non-modal and resizable, so
// nothing in the panel changes its height and the rest of DUO stays usable. Each kind
// remembers its size. No button is the default one: Enter presses nothing. Escape closes.
class TransferWindow : public QDialog
{
    Q_OBJECT

public:
    // `key`: the name its size is kept under.
    TransferWindow(core::WindowLayoutState &state, const QString &key, const QSize &usual, QWidget *parent);
    void present(); // shows it, or brings it to the front

protected:
    void hideEvent(QHideEvent *event) override;

private:
    core::WindowLayoutState &m_state;
    QString m_key;
};

// "[20 файлів]": what to do with each file. Only the exceptions are marked; the rest follow the
// button of the card. "Готово" hands the marks over, closing the window any other way drops
// what was changed here.
class ConflictListWindow : public TransferWindow
{
    Q_OBJECT

public:
    ConflictListWindow(core::WindowLayoutState &state, const core::TransferQuestion &question,
                       const QList<core::KeepVersions> &marks, QWidget *parent);

    core::ConflictListModel *model() const { return m_model; }
    QTableView *table() const { return m_table; }
    QLineEdit *filter() const { return m_filter; }
    QPushButton *doneButton() const { return m_done; }
    QString footerText() const;

signals:
    void marksChosen(const QList<core::KeepVersions> &marks);

private:
    void showCounts();

    core::ConflictListModel *m_model = nullptr;
    QLineEdit *m_filter = nullptr;
    QTableView *m_table = nullptr;
    QLabel *m_footer = nullptr;
    QPushButton *m_done = nullptr;
};

// "[30 файлів]": the names that are not in the target yet.
class NewNamesWindow : public TransferWindow
{
    Q_OBJECT

public:
    NewNamesWindow(core::WindowLayoutState &state, const core::TransferQuestion &question, QWidget *parent);
    QListView *list() const { return m_list; }

private:
    QListView *m_list = nullptr;
};

// "Подробиці": where each object of a finished task ended, one line per group, each opening to
// its names; a failed one with its reason. It keeps its own copy of the result, so it stays
// when the row leaves the list.
class DetailsWindow : public TransferWindow
{
    Q_OBJECT

public:
    DetailsWindow(core::WindowLayoutState &state, const core::TransferTaskInfo &task, QWidget *parent);
    QTreeView *tree() const { return m_tree; }

private:
    QTreeView *m_tree = nullptr;
};

// "Подробиці" of a line that counts several reasons (task 035: opening several files): one line per reason with
// how many, each opening to its names.
class ReasonsWindow : public TransferWindow
{
    Q_OBJECT

public:
    struct Group
    {
        QString reason;
        QStringList paths; // may be empty: then only the count
        qsizetype count = 0;
    };
    // `head`: the line it tells of.
    ReasonsWindow(core::WindowLayoutState &state, const QString &head, const QList<Group> &groups, QWidget *parent);
    QTreeView *tree() const { return m_tree; }

private:
    QTreeView *m_tree = nullptr;
};

} // namespace duo::app
