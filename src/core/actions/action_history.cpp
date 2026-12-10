#include "duo/core/actions/action_history.h"

#include "duo/core/transfers/transfer_names.h"
#include "duo/core/transfers/transfer_queue.h"

#include <QFileInfo>
#include <QHash>

#include <algorithm>

namespace duo::core {

namespace {

qsizetype indexOf(const QList<ActionStep> &steps, quint64 id)
{
    const auto it = std::find_if(steps.begin(), steps.end(), [id](const ActionStep &step) { return step.id == id; });
    return it == steps.end() ? -1 : it - steps.begin();
}

} // namespace

ActionHistory::ActionHistory(std::shared_ptr<platform::TransferFileSystem> fs, TransferQueue &queue, QObject *parent)
    : QObject(parent)
    , m_fs(std::move(fs))
    , m_queue(queue)
{
    connect(&m_queue, &TransferQueue::taskFinished, this, &ActionHistory::onTaskFinished);
}

void ActionHistory::add(ActionStep step)
{
    if (step.files() + step.folders() == 0)
        return;
    push(m_undo, std::move(step));
    m_redo.clear();
    emit changed();
}

bool ActionHistory::nameNewObject(const QString &from, const QString &to)
{
    if (m_undo.isEmpty() || m_running != 0)
        return false;
    ActionStep &last = m_undo.last();
    if ((last.kind != ActionKind::NewFolder && last.kind != ActionKind::NewFile) || last.objects.first().path != from)
        return false;
    last.objects.first().path = to;
    last.name = QFileInfo(to).fileName();
    emit changed();
    return true;
}

const ActionStep *ActionHistory::next(bool redo) const
{
    const QList<ActionStep> &steps = redo ? m_redo : m_undo;
    return steps.isEmpty() ? nullptr : &steps.last();
}

StepRequest ActionHistory::prepare(bool redo) const
{
    StepRequest request;
    request.redo = redo;
    if (m_running != 0) {
        request.state = StepRequest::State::Busy;
        return request;
    }
    const ActionStep *step = next(redo);
    if (!step)
        return request;
    request.state = StepRequest::State::Ready;
    request.step = step->id;
    // A step works in one or two folders: each disk is asked once.
    QHash<QString, bool> trashes;
    QString top; // the copied folder the next objects are in
    for (const DoneObject &object : step->objects) {
        const bool inside = !top.isEmpty() && object.path.startsWith(top);
        const bool folder = object.kind == DoneObject::Kind::MadeFolder;
        if (object.kind != DoneObject::Kind::Appeared && !(folder && step->kind == ActionKind::Copy))
            continue;
        if (!inside) {
            top.clear();
            const QString parent = QFileInfo(object.path).absolutePath();
            if (!trashes.contains(parent))
                trashes.insert(parent, !QFileInfo::exists(parent) || m_fs->hasTrash(parent)); // gone: no question
            if (trashes.value(parent))
                continue;
            request.forGood.append(object.path);
            if (folder)
                top = object.path + QLatin1Char('/');
        }
        request.files += object.files;
        request.folders += object.folders;
    }
    return request;
}

quint64 ActionHistory::start(const StepRequest &request)
{
    if (request.state != StepRequest::State::Ready || m_running != 0)
        return 0;
    const QList<ActionStep> &steps = request.redo ? m_redo : m_undo;
    const qsizetype index = indexOf(steps, request.step);
    if (index < 0)
        return 0; // a new action came while the question was open
    m_running = m_queue.addStep(steps[index], request.redo, request.asks());
    return m_running;
}

void ActionHistory::onTaskFinished(quint64 id)
{
    const bool ours = id == m_running;
    if (ours)
        m_running = 0;
    const std::optional<TransferTaskInfo> task = m_queue.task(id);
    if (!task)
        return;
    if (!task->takesStep()) {
        ActionStep step;
        step.task = id;
        step.kind = task->kind == TransferKind::Copy   ? ActionKind::Copy
                    : task->kind == TransferKind::Move ? ActionKind::Move
                                                       : ActionKind::Delete;
        if (task->items.size() == 1)
            step.name = folderName(task->items.first().source);
        if (!task->items.isEmpty())
            step.sourceFolder = QFileInfo(task->items.first().source).absolutePath();
        step.targetFolder = task->targetFolder;
        step.objects = task->journal;
        add(std::move(step));
        return;
    }
    if (!ours || task->totalObjects == 0)
        return; // cancelled before it started: the step stays
    const bool redo = task->kind == TransferKind::Redo;
    QList<ActionStep> &from = redo ? m_redo : m_undo;
    const qsizetype index = indexOf(from, task->step.id);
    if (index >= 0) {
        from.removeAt(index);
        if (!task->left.isEmpty()) {
            ActionStep rest = task->step;
            rest.objects = task->left;
            rest.id = ++m_lastId;
            from.insert(index, rest);
        }
    }
    ActionStep done = task->step;
    done.task = id;
    done.objects = task->journal;
    if (done.files() + done.folders() > 0)
        push(redo ? m_undo : m_redo, std::move(done));
    emit changed();
}

void ActionHistory::push(QList<ActionStep> &steps, ActionStep step)
{
    step.id = ++m_lastId;
    steps.append(std::move(step));
    if (steps.size() > kMaxSteps)
        steps.removeFirst();
}

} // namespace duo::core
