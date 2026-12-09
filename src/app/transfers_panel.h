#pragma once

#include <QFrame>
#include <QHash>
#include <QPointer>
#include <QPushButton>

#include <functional>

#include "duo/core/layout/window_layout_state.h"
#include "duo/core/transfers/transfer_queue.h"
#include "transfer_texts.h"
#include "transfers_panel_state.h"

class QLabel;
class QScrollArea;
class QVBoxLayout;

namespace duo::app {

class ConflictListWindow;
class DetailsWindow;
class NewNamesWindow;
class TransferLine;

// Tries the failed objects of a finished task again, or a task that did not start.
void retryTransfer(core::TransferQueue &queue, quint64 id);
// The context menu of a task (its row, or the status bar): pause, up in the queue, show the
// folder... It deletes itself when closed.
void showTransferMenu(core::TransferQueue &queue, const core::TransferTaskInfo &task, QWidget *parent,
                      const QPoint &globalPosition, const std::function<void(const QString &)> &showFolder);

// One choice of a card (task 024): one wide button with the name of the choice and what it does.
class ChoiceButton : public QPushButton
{
public:
    // `html`: what it does.
    ChoiceButton(const QString &name, const QString &html, QWidget *parent = nullptr);
    void setCompact(bool compact);

    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

// The one question of a task (docs/design/transfer-conflicts.md sections 3 and 4; the look and
// the texts: the mockup of tasks 021 and 024), in one light frame: the title, the facts with
// their counts as links, the question, then one wide button per choice with what it does, in
// numbers. One file: its two versions instead of the facts. The links open windows; the rows
// marked there change the facts and the outcomes here. No button is the default: Enter does
// nothing; Escape cancels the task.
class QuestionCard : public QFrame
{
    Q_OBJECT

public:
    explicit QuestionCard(QWidget *parent = nullptr);

    // Shows the question of `task`; another question forgets the marks.
    void setTask(const core::TransferTaskInfo &task, bool newQuestion);
    const QList<core::KeepVersions> &marks() const { return m_marks; }
    void setMarks(const QList<core::KeepVersions> &marks);
    const TransferTexts::Card &shown() const { return m_card; }
    // Small margins, so that the whole card fits in the smallest window.
    void setCompact(bool compact);
    QPushButton *button(core::ConflictOutcome outcome) const { return m_buttons.value(int(outcome)); }

signals:
    void answered(const core::ConflictAnswer &answer);
    void cancelTask();
    void conflictsWanted();
    void newNamesWanted();
    void heightChanged(); // built anew

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void build();
    void applyCompact();
    void addVersions(QVBoxLayout *layout);
    QLabel *textLabel(const QString &html, bool bold = false);

    core::TransferTaskInfo m_task;
    QList<core::KeepVersions> m_marks; // empty, or one per file of the question
    TransferTexts::Card m_card;
    QVBoxLayout *m_choices = nullptr;
    bool m_compact = false;
    QHash<int, QPushButton *> m_buttons; // by ConflictOutcome
};

// The 3 px line under a task: how far it is, blue at work, red with failures.
class TransferBar : public QWidget
{
public:
    explicit TransferBar(QWidget *parent = nullptr);
    void set(int percent, bool failed);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    int m_percent = 0;
    bool m_failed = false;
};

// One task: its TransferLine; the bar, unless nothing was started; the card while the task asks.
// The other actions (pause, up, show the folder) are in the row's context menu.
class TransferRow : public QWidget
{
    Q_OBJECT

public:
    TransferRow(core::TransferQueue &queue, quint64 id, QWidget *parent = nullptr);

    quint64 id() const { return m_id; }
    void setInfo(const core::TransferTaskInfo &info);
    const core::TransferTaskInfo &info() const { return m_info; }
    bool needsDecision() const;
    QuestionCard *card() const { return m_card; }
    TransferBar *bar() const { return m_bar; }
    TransferLine *line() const { return m_line; }

signals:
    void showFolder(const QString &folder);
    void detailsWanted();
    void heightChanged(); // the card was built, or went away

protected:
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    core::TransferQueue &m_queue;
    quint64 m_id;
    core::TransferTaskInfo m_info;
    TransferLine *m_line = nullptr;
    TransferBar *m_bar = nullptr;
    QuestionCard *m_card = nullptr;
    QString m_questionKey;   // the question shown, so a new one rebuilds the card
    bool m_answered = false; // a button was pressed; the queue has not taken the question away yet
};

// The flat, non-modal list of transfers above the status bar (tasks 020, 021, 024): one
// TransferRow per task in one column, under the same edges as the columns of the status bar.
// What it lists and when it is open: TransfersPanelState. It is opened and closed with the
// toggle of the status bar, or with Escape when the focus is in it. It is exactly as high as
// its rows, up to the room the window has; past that it scrolls. Lists open in windows of their
// own (transfer_windows.h), so opening one never changes its height. It never takes the keyboard
// from the panes unless clicked.
class TransfersPanel : public QFrame
{
    Q_OBJECT

public:
    TransfersPanel(core::TransferQueue &queue, core::WindowLayoutState &state, QWidget *parent = nullptr);

    // Reads the queue again (on its changed()).
    void refreshFromQueue();
    TransferRow *row(quint64 id) const { return m_rows.value(id); }
    QList<TransferRow *> rows() const; // from the top
    bool toggleShown() const { return m_panelState.toggleShown(); }
    bool isOpen() const { return m_panelState.isOpen(); }
    bool hasQuestion() const { return m_panelState.questionTask() != 0; }
    QList<quint64> tasks() const { return m_panelState.rows(); }
    void toggle();
    // The finished task whose result the status bar shows, 0: none.
    void setResultShown(quint64 task);
    void scrollToTask(quint64 id);
    // The height its rows need, without anything below them.
    int contentHeight() const;

    // The windows of a task (one of each kind per task; nullptr when not open).
    void openConflictList(quint64 id);
    void openNewNames(quint64 id);
    void openDetails(quint64 id);
    ConflictListWindow *conflictList(quint64 id) const;
    NewNamesWindow *newNames(quint64 id) const;
    DetailsWindow *details(quint64 id) const;

signals:
    void showFolder(const QString &folder);
    // toggleShown(), isOpen(), hasQuestion() or tasks() may have changed.
    void stateChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    int columnWidth() const;
    void fitHeight();
    void followState(); // shown or hidden
    TransferRow *addRow(quint64 id);
    TransferRow *decisionRow() const; // the first one
    void closeAnsweredWindows();

    core::TransferQueue &m_queue;
    core::WindowLayoutState &m_state;
    QString m_decisionShown; // the decision last scrolled to, so the user can scroll away
    TransfersPanelState m_panelState;
    QScrollArea *m_scroll = nullptr;
    QVBoxLayout *m_rowsLayout = nullptr;
    QHash<quint64, TransferRow *> m_rows;
    QHash<quint64, QPointer<ConflictListWindow>> m_conflictLists;
    QHash<quint64, QPointer<NewNamesWindow>> m_newNames;
    QHash<quint64, QPointer<DetailsWindow>> m_detailWindows;
};

} // namespace duo::app
