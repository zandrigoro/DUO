#pragma once

#include <QAbstractButton>
#include <QFrame>
#include <QHash>
#include <QPointer>

#include "duo/core/layout/window_layout_state.h"
#include "duo/core/transfers/transfer_queue.h"
#include "transfer_texts.h"

class QLabel;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace duo::app {

class ConflictListWindow;
class DetailsWindow;
class ElidedLabel;
class NewNamesWindow;

// The one question of a task (docs/design/transfer-conflicts.md sections 3 and 4; the look and
// the texts: the mockup of task 021), in one light frame: the title, the facts with their
// counts as links, the question, then one button per choice with what it does next to it, in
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
    void addVersions(QVBoxLayout *layout);
    QLabel *textLabel(const QString &html, bool bold = false);

    core::TransferTaskInfo m_task;
    QList<core::KeepVersions> m_marks; // empty, or one per file of the question
    TransferTexts::Card m_card;
    QHash<int, QPushButton *> m_buttons; // by ConflictOutcome
};

// The 3 px line under a task: how far it is, blue at work, green done, red failed.
class TransferBar : public QWidget
{
public:
    explicit TransferBar(QWidget *parent = nullptr);
    void set(int percent, core::TransferState state, bool failures);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    int m_percent = 0;
    core::TransferState m_state = core::TransferState::Queued;
    bool m_failures = false;
};

// One task: what | which objects, from where to where | bytes | percent | a button, in columns
// that have the same widths in every row; the bar; the card while the task asks. The other
// actions (pause, up, show the folder) are in the row's context menu.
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
    QPushButton *button() const { return m_action; } // "Скасувати" or "Повторити"; else hidden
    QLabel *detailsLink() const { return m_details; }
    ElidedLabel *what() const { return m_what; }

signals:
    void showFolder(const QString &folder);
    void detailsWanted();
    void heightChanged(); // the card was built, or went away

protected:
    void contextMenuEvent(QContextMenuEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void showInfo();

    core::TransferQueue &m_queue;
    quint64 m_id;
    core::TransferTaskInfo m_info;
    ElidedLabel *m_kind = nullptr;
    ElidedLabel *m_what = nullptr;
    QLabel *m_details = nullptr; // " · Подробиці"
    QWidget *m_bytesCell = nullptr;
    QWidget *m_percentCell = nullptr;
    QWidget *m_actionCell = nullptr;
    ElidedLabel *m_bytes = nullptr;
    ElidedLabel *m_percent = nullptr;
    QPushButton *m_action = nullptr;
    TransferBar *m_bar = nullptr;
    QuestionCard *m_card = nullptr;
    QString m_questionKey;   // the question shown, so a new one rebuilds the card
    bool m_answered = false; // a button was pressed; the queue has not taken the question away yet
};

// A small painted ⌄ (no font glyph): "hide the panel". A chevron, not ×, so it is not read
// as "cancel this task".
class HideChevron : public QAbstractButton
{
    Q_OBJECT

public:
    explicit HideChevron(QWidget *parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

// The flat, non-modal list of transfers above the window status bar (tasks 020, 021): one
// TransferRow per task in one column of at most kColumnWidth, and ⌄ at the right to hide it.
// Escape with the focus in it hides it too. It is exactly as high as its rows, up to the room
// the window has; past that it scrolls. Lists open in windows of their own (transfer_windows.h),
// so opening one never changes its height. It never takes the keyboard from the panes unless
// clicked. When nothing is left to list, it hides itself (020-fix-7).
class TransfersPanel : public QFrame
{
    Q_OBJECT

public:
    static constexpr int kColumnWidth = 760;

    TransfersPanel(core::TransferQueue &queue, core::WindowLayoutState &state, QWidget *parent = nullptr);

    // Reads the queue again (on its changed()).
    void refreshFromQueue();
    TransferRow *row(quint64 id) const { return m_rows.value(id); }
    QList<TransferRow *> rows() const; // from the top
    bool isEmpty() const { return m_rows.isEmpty(); }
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
    // ⌄ was clicked, or Escape pressed in the panel.
    void hiddenByUser();
    // The last row went away, so the panel hid itself.
    void hiddenAsEmpty();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    int columnWidth() const;
    void fitHeight();
    TransferRow *addRow(quint64 id);
    TransferRow *decisionRow() const; // the first one
    void closeAnsweredWindows();

    core::TransferQueue &m_queue;
    core::WindowLayoutState &m_state;
    QString m_decisionShown; // the decision last scrolled to, so the user can scroll away
    HideChevron *m_hide = nullptr;
    QScrollArea *m_scroll = nullptr;
    QVBoxLayout *m_rowsLayout = nullptr;
    QHash<quint64, TransferRow *> m_rows;
    QHash<quint64, QPointer<ConflictListWindow>> m_conflictLists;
    QHash<quint64, QPointer<NewNamesWindow>> m_newNames;
    QHash<quint64, QPointer<DetailsWindow>> m_detailWindows;
};

} // namespace duo::app
