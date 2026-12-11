#pragma once

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include "duo/core/actions/action_history.h"
#include "duo/core/transfers/transfer_queue.h"
#include "transfer_looks.h"
#include "transfer_texts.h"

namespace duo::app {

class TransferLine;

// The chevron in the right corner of the status bar: up opens the transfers panel, down closes it.
class PanelToggle : public FlatIconButton
{
    Q_OBJECT

public:
    explicit PanelToggle(QWidget *parent = nullptr);
    // `waiting`: orange, DUO waits for an answer.
    void set(bool open, bool waiting);
    QColor color() const; // of the chevron

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    bool m_open = false;
    bool m_waiting = false;
};

// The status bar of the window (tasks 021 and 024). At work it shows the same line as a row
// of the panel, its columns in the same places, and a thin line on its top edge says how far the work is.
// Else one line: what happened and why, and the actions of that message right after it. What the
// open panel shows is not repeated here. In the right corner the one toggle of the panel. Its
// height never changes.
//
// The result of a task stays until the user does something next in the window: the first click
// or key press at least kResultMinMs after the result could be seen (020-fix-5). Mouse moves,
// scrolling and the window only gaining focus do not count; the click or key still does its own
// job. A failure stays until a newer task, or until it is closed. An application event filter
// is installed only meanwhile.
//
// After an action that can be undone comes "Скасувати", after an undo "Повторити дію" (task 025),
// as long as that is what Ctrl+Z or Ctrl+Y would do next.
class StatusMessage : public QWidget
{
    Q_OBJECT

public:
    StatusMessage(core::TransferQueue &queue, const core::ActionHistory &history, QWidget *parent = nullptr);

    static constexpr int kResultMinMs = 1500;
    static constexpr int kBarHeight = 32;
    static constexpr int kButtonHeight = 22;

    // Reads the queue again (on its changed()).
    void refreshFromQueue();
    // Another message for `ms` milliseconds, or until the state of the transfers changes.
    // Failed: its first words, up to the ":", are red. `step`: the step of the history it tells of.
    // `details`: "Подробиці" after it, which asks for noticeDetailsWanted().
    void showNotice(const QString &text, int ms, TransferTexts::State state, quint64 step = 0, bool details = false);
    // Shows the result of the finished task `task`; any newer task replaces it.
    void showResult(quint64 task);
    void clearResult();
    bool showsResult() const { return m_result != 0; }
    struct Panel
    {
        bool toggleShown = false; // there is something to open
        bool open = false;
        bool question = false;    // one waits for an answer
        QList<quint64> rows;      // the tasks in it
    };
    void setPanel(const Panel &panel);

    const TransferTexts::Status &status() const { return m_status; }
    bool inOpenPanel() const; // the open panel shows what status() says
    // The message, or the text and the columns at work, one after another; empty when the open panel has it.
    QString shownText() const;
    ElidedLabel *label() const { return m_label; }
    TransferLine *line() const { return m_line; } // hidden when nothing is at work
    TextLink *undoLink() const { return m_undo; }
    TextLink *redoLink() const { return m_redo; }
    TextLink *detailsLink() const { return m_details; }
    TextLink *retryLink() const { return m_retry; }
    DismissButton *dismissButton() const { return m_dismiss; }
    PanelToggle *toggle() const { return m_toggle; }

signals:
    void stepWanted(bool redo);
    void detailsWanted(quint64 task);
    void noticeDetailsWanted();
    void panelToggled();
    void resultShown(quint64 task); // 0: no longer any
    void showFolder(const QString &folder);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void showStatus();
    void showStepLinks(bool notice);

    core::TransferQueue &m_queue;
    const core::ActionHistory &m_history;
    TransferLine *m_line = nullptr;
    QWidget *m_textPage = nullptr;
    ElidedLabel *m_label = nullptr;
    TextLink *m_undo = nullptr;
    TextLink *m_redo = nullptr;
    TextLink *m_details = nullptr;
    TextLink *m_retry = nullptr;
    DismissButton *m_dismiss = nullptr;
    PanelToggle *m_toggle = nullptr;
    Panel m_panel;
    TransferTexts::Status m_status;
    QString m_notice;
    TransferTexts::State m_noticeState = TransferTexts::State::Idle;
    quint64 m_noticeStep = 0;
    bool m_noticeDetails = false;
    QTimer m_noticeTimer;
    quint64 m_result = 0;
    QElapsedTimer m_resultClock; // started once the window is active with the result shown
};

} // namespace duo::app
