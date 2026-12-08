#pragma once

#include <QAbstractButton>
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

// The question of a conflict, in one light frame (020-fix-5): what is already there, the
// two objects, then "For all in this task" and the choices on one line, the main choice
// first and drawn as the default button, Skip last. With the keyboard focus in the card
// (a click or Tab, never given by itself), Enter means the main choice and Escape Skip.
class DecisionCard : public QFrame
{
    Q_OBJECT

public:
    explicit DecisionCard(QWidget *parent = nullptr);

    void build(const core::TransferConflict &conflict);
    bool forAll() const;
    // The choice that Enter means: Merge, Replace or Keep both by the kind of conflict.
    static core::ConflictChoice mainChoice(core::ConflictKind kind);

signals:
    void chosen(core::ConflictChoice choice);
    void otherNameChosen(const QString &name);

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void showOtherName();
    void submitOtherName();

    std::optional<core::TransferConflict> m_conflict;
    QCheckBox *m_forAll = nullptr;
    QWidget *m_otherNameRow = nullptr;
    QLineEdit *m_otherName = nullptr;
    QLabel *m_otherNameError = nullptr;
};

// One task in the transfers list: name, bar, numbers, the current file; under them, on the
// left, the task's own buttons (Pause / Resume, Cancel, Up, Retry, Remove, Show); the failed
// objects with their reasons; a conflict as a DecisionCard. Text and buttons stay within
// kRowWidth, so nothing is far from the rest on a wide window.
class TransferRow : public QFrame
{
    Q_OBJECT

public:
    static constexpr int kRowWidth = 720;

    TransferRow(core::TransferQueue &queue, quint64 id, QWidget *parent = nullptr);

    quint64 id() const { return m_id; }
    void setInfo(const core::TransferTaskInfo &info);
    const core::TransferTaskInfo &info() const { return m_info; }
    // A decision waits here, or the task did not start, or some of its objects failed.
    bool needsDecision() const;
    bool hasProblem() const;
    DecisionCard *card() const { return m_card; }

signals:
    // "Show": open this folder in the active pane.
    void showFolder(const QString &folder);

private:
    QPushButton *addButton(QLayout *layout, const QString &text);

    core::TransferQueue &m_queue;
    quint64 m_id;
    core::TransferTaskInfo m_info;
    QLabel *m_title = nullptr;
    QProgressBar *m_bar = nullptr;
    QLabel *m_progress = nullptr;
    QLabel *m_current = nullptr;
    QWidget *m_buttons = nullptr;
    QPushButton *m_pause = nullptr;
    QPushButton *m_cancel = nullptr;
    QPushButton *m_up = nullptr;
    QPushButton *m_retry = nullptr;
    QPushButton *m_remove = nullptr;
    QPushButton *m_show = nullptr;
    QWidget *m_failedRow = nullptr;
    QLabel *m_failed = nullptr;
    QPushButton *m_reasonsButton = nullptr;
    QPlainTextEdit *m_reasons = nullptr;
    bool m_reasonsOpened = false; // opened once when the failures appeared
    DecisionCard *m_card = nullptr;
    QString m_conflictKey; // the conflict shown, so a new one rebuilds the card
};

// A small painted × (no font glyph).
class CloseCross : public QAbstractButton
{
    Q_OBJECT

public:
    explicit CloseCross(QWidget *parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

// The flat, non-modal list of transfers above the window status bar (task 020): the title
// with "Cancel all" (two or more active tasks) and × at the right; one TransferRow per task
// that needs to be seen. A task that ended well is not listed: the status bar block shows its
// result (020-fix-5). It never takes the keyboard from the panes unless clicked.
class TransfersPanel : public QFrame
{
    Q_OBJECT

public:
    explicit TransfersPanel(core::TransferQueue &queue, QWidget *parent = nullptr);

    // Reads the queue again (on its changed()).
    void refreshFromQueue();
    TransferRow *row(quint64 id) const { return m_rows.value(id); }
    // Scrolls to the first row that waits for a decision, else to the first with a problem.
    void scrollToAttention();

signals:
    void showFolder(const QString &folder);
    // × was clicked.
    void hiddenByUser();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    // The panel grows to show its rows, up to a share of the window, but always enough to show
    // a whole row that waits for a decision; past that, it scrolls.
    void fitHeight();
    TransferRow *firstRow(bool (TransferRow::*test)() const) const;

    core::TransferQueue &m_queue;
    QString m_decisionShown; // the decision last scrolled to, so the user can scroll away
    QPushButton *m_cancelAll = nullptr;
    QLabel *m_empty = nullptr;
    QScrollArea *m_scroll = nullptr;
    QVBoxLayout *m_rowsLayout = nullptr;
    QHash<quint64, TransferRow *> m_rows;
};

} // namespace duo::app
