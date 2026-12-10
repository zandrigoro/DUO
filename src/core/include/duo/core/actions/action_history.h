#pragma once

#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/transfers/action_step.h"

#include <QList>
#include <QObject>
#include <QStringList>

#include <memory>

namespace duo::core {

class TransferQueue;

// What Ctrl+Z or Ctrl+Y is about to do. Nothing is done before ActionHistory::start().
struct StepRequest
{
    enum class State {
        Ready,
        Nothing, // no such step
        Busy,    // an undo or a redo is not finished yet
    };
    State state = State::Nothing;
    bool redo = false;
    quint64 step = 0;
    // The step takes these copies away from a disk without a Trash: they would be deleted for
    // good, so the user is always asked first. Empty: no question.
    QStringList forGood = {};
    qint64 files = 0; // how many they are
    qint64 folders = 0;

    bool asks() const { return !forGood.isEmpty(); }
};

// The file actions done since DUO started, for undo and redo (task 025): one history for the
// window, at most kMaxSteps, not saved. A copy, a move and a delete to the Trash come from the
// finished tasks of the queue, with what they really did; a rename, a new folder and a new file
// from FileActions. What was deleted for good is not here and changes nothing.
//
// Undo and redo run as tasks of the queue, one at a time. What an undo did becomes a redo step,
// and the reverse. Objects that could not go now but may later (in use, no disk, cancelled) stay
// as a step of their own; those that never can (changed, the place is taken) leave the history.
class ActionHistory : public QObject
{
    Q_OBJECT

public:
    static constexpr qsizetype kMaxSteps = 50;

    // `queue` must outlive this object; `fs` is the queue's.
    ActionHistory(std::shared_ptr<platform::TransferFileSystem> fs, TransferQueue &queue,
                  QObject *parent = nullptr);

    // A new action: the redo steps go.
    void add(ActionStep step);
    // The folder or file `from` of the last step, just created, got its real name: still one
    // step. False: the last step is another one.
    bool nameNewObject(const QString &from, const QString &to);

    const QList<ActionStep> &undoSteps() const { return m_undo; } // the next one is the last
    const QList<ActionStep> &redoSteps() const { return m_redo; }
    // The step that goes next, or nullptr.
    const ActionStep *next(bool redo) const;

    StepRequest prepare(bool redo) const;
    // The user agreed, or the request does not ask. Returns the task's id, or 0.
    quint64 start(const StepRequest &request);

signals:
    void changed();

private:
    void onTaskFinished(quint64 id);
    void push(QList<ActionStep> &steps, ActionStep step);

    std::shared_ptr<platform::TransferFileSystem> m_fs;
    TransferQueue &m_queue;
    QList<ActionStep> m_undo;
    QList<ActionStep> m_redo;
    quint64 m_lastId = 0;
    quint64 m_running = 0; // the undo or redo task that is not finished
};

} // namespace duo::core
