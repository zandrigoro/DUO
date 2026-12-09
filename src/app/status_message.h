#pragma once

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include "duo/core/transfers/transfer_queue.h"
#include "transfer_texts.h"

class QPushButton;

namespace duo::app {

class ElidedLabel;

// The message of the window status bar (task 021): one text, right aligned, with at most one
// small button after it. It says the state of the transfers and, when something is wrong, the
// reason, so nothing has to be clicked to learn what happened. Its height never changes.
//
// The result of a task that ended well stays until the user does something next in the window:
// the first click or key press at least kResultMinMs after the result could be seen
// (020-fix-5). Mouse moves, scrolling and the window only gaining focus do not count; the click
// or key still does its own job. An application event filter is installed only meanwhile.
class StatusMessage : public QWidget
{
    Q_OBJECT

public:
    explicit StatusMessage(core::TransferQueue &queue, QWidget *parent = nullptr);

    static constexpr int kResultMinMs = 1500;
    static constexpr int kBarHeight = 26; // of the status bar
    static constexpr int kButtonHeight = 20;

    // Reads the queue again (on its changed()).
    void refreshFromQueue();
    // Another message for `ms` milliseconds, or until the state of the transfers changes.
    // `bad`: something was not done (red).
    void showNotice(const QString &text, int ms, bool bad = false);
    // Shows the result of task `task`, which ended well; any newer task replaces it.
    void showResult(quint64 task);
    void clearResult();
    bool showsResult() const { return m_result != 0; }

    const TransferTexts::Status &status() const { return m_status; }
    QString shownText() const;
    ElidedLabel *label() const { return m_label; }
    QPushButton *button() const { return m_button; } // hidden when there is nothing to do

signals:
    // The button: show the list at this task.
    void taskWanted(quint64 task);
    // A click on the text of a transfer: show or hide the list.
    void listToggled();
    // The user did something next, so the result was seen.
    void resultSeen();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void showStatus();

    core::TransferQueue &m_queue;
    ElidedLabel *m_label = nullptr;
    QPushButton *m_button = nullptr;
    TransferTexts::Status m_status;
    QString m_notice;
    bool m_badNotice = false;
    QTimer m_noticeTimer;
    quint64 m_result = 0;
    QElapsedTimer m_resultClock; // started once the window is active with the result shown
};

} // namespace duo::app
