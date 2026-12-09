#pragma once

#include <QAbstractButton>
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include "duo/core/transfers/transfer_queue.h"
#include "transfer_texts.h"

class QLabel;

namespace duo::app {

class ElidedLabel;
class StateDot;
class TransferLine;

// The chevron in the right corner of the status bar: up opens the transfers panel, down closes it.
class PanelToggle : public QAbstractButton
{
    Q_OBJECT

public:
    explicit PanelToggle(QWidget *parent = nullptr);
    void setOpen(bool open);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    bool m_open = false;
};

// The status bar of the window (tasks 021 and 024). At work it shows the same columns as a row
// of the panel, in the same places, and a thin line on its top edge says how far the work is.
// Else one line: a dot, what happened and why, and the actions of that message right after it.
// In the right corner the one toggle of the panel. Its height never changes.
//
// The result of a task stays until the user does something next in the window: the first click
// or key press at least kResultMinMs after the result could be seen (020-fix-5). Mouse moves,
// scrolling and the window only gaining focus do not count; the click or key still does its own
// job. A result that can be tried again stays until a newer task. An application event filter
// is installed only meanwhile.
class StatusMessage : public QWidget
{
    Q_OBJECT

public:
    explicit StatusMessage(core::TransferQueue &queue, QWidget *parent = nullptr);

    static constexpr int kResultMinMs = 1500;
    static constexpr int kBarHeight = 32;
    static constexpr int kButtonHeight = 22;

    // Reads the queue again (on its changed()).
    void refreshFromQueue();
    // Another message for `ms` milliseconds, or until the state of the transfers changes.
    // The dot: Done, Failed (also the text is red) or Idle for none.
    void showNotice(const QString &text, int ms, TransferTexts::State state);
    // Shows the result of the finished task `task`; any newer task replaces it.
    void showResult(quint64 task);
    void clearResult();
    bool showsResult() const { return m_result != 0; }
    // The panel: whether there is something to open, and whether it is open.
    void setToggle(bool shown, bool open);

    const TransferTexts::Status &status() const { return m_status; }
    // The message, or the texts of the columns one after another.
    QString shownText() const;
    ElidedLabel *label() const { return m_label; }
    TransferLine *line() const { return m_line; } // hidden when nothing is at work
    QLabel *detailsLink() const { return m_details; }
    QLabel *retryLink() const { return m_retry; }
    PanelToggle *toggle() const { return m_toggle; }

signals:
    void detailsWanted(quint64 task);
    void panelToggled();
    void showFolder(const QString &folder);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void showStatus();
    QLabel *addLink(const QString &text);

    core::TransferQueue &m_queue;
    TransferLine *m_line = nullptr;
    QWidget *m_textPage = nullptr;
    StateDot *m_dot = nullptr;
    ElidedLabel *m_label = nullptr;
    QLabel *m_details = nullptr;
    QLabel *m_retry = nullptr;
    PanelToggle *m_toggle = nullptr;
    TransferTexts::Status m_status;
    QString m_notice;
    TransferTexts::State m_noticeState = TransferTexts::State::Idle;
    QTimer m_noticeTimer;
    quint64 m_result = 0;
    QElapsedTimer m_resultClock; // started once the window is active with the result shown
};

} // namespace duo::app
