#pragma once

#include <QFrame>
#include <QHash>

#include "duo/core/transfers/transfer_queue.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace duo::app {

// One task in the transfers list: name, bar, numbers, the current file; Pause / Resume,
// Cancel, Up; a conflict with its choices in place; the failed files; Show.
class TransferRow : public QFrame
{
    Q_OBJECT

public:
    TransferRow(core::TransferQueue &queue, quint64 id, QWidget *parent = nullptr);

    quint64 id() const { return m_id; }
    void setInfo(const core::TransferTaskInfo &info);

signals:
    // "Show": open this folder in the active pane.
    void showFolder(const QString &folder);

private:
    void buildConflict(const core::TransferConflict &conflict);
    void answer(core::ConflictChoice choice);
    void submitOtherName();
    QPushButton *addButton(QLayout *layout, const QString &text);

    core::TransferQueue &m_queue;
    quint64 m_id;
    core::TransferTaskInfo m_info;
    QLabel *m_title = nullptr;
    QProgressBar *m_bar = nullptr;
    QLabel *m_progress = nullptr;
    QLabel *m_current = nullptr;
    QPushButton *m_pause = nullptr;
    QPushButton *m_cancel = nullptr;
    QPushButton *m_up = nullptr;
    QPushButton *m_show = nullptr;
    QPushButton *m_retry = nullptr;
    QWidget *m_failedRow = nullptr;
    QLabel *m_failed = nullptr;
    QPushButton *m_reasonsButton = nullptr;
    QPlainTextEdit *m_reasons = nullptr;
    QWidget *m_conflictBox = nullptr;
    QString m_conflictKey; // the conflict shown, so a new one rebuilds the box
    QCheckBox *m_forAll = nullptr;
    QWidget *m_otherNameRow = nullptr;
    QLineEdit *m_otherName = nullptr;
    QLabel *m_otherNameError = nullptr;
};

// The flat, non-modal list of transfers above the window status bar (task 020): "Cancel
// all" and "Clear" at the top, one TransferRow per task. It never takes the keyboard from the
// panes unless clicked.
class TransfersPanel : public QFrame
{
    Q_OBJECT

public:
    explicit TransfersPanel(core::TransferQueue &queue, QWidget *parent = nullptr);

    // Reads the queue again (on its changed()).
    void refreshFromQueue();
    TransferRow *row(quint64 id) const { return m_rows.value(id); }

signals:
    void showFolder(const QString &folder);

private:
    core::TransferQueue &m_queue;
    QPushButton *m_cancelAll = nullptr;
    QPushButton *m_clear = nullptr;
    QLabel *m_empty = nullptr;
    QScrollArea *m_scroll = nullptr;
    QVBoxLayout *m_rowsLayout = nullptr;
    QHash<quint64, TransferRow *> m_rows;
};

} // namespace duo::app
