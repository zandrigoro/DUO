#include "bulk_probe.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QMimeData>
#include <QTextStream>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <functional>
#include <utility>

#include "after_first_paint.h"
#include "duo/core/list/file_list_model.h"
#include "main_window.h"
#include "navigation_keys.h"
#include "pane_widget.h"
#include "status_message.h"

namespace duo::app {

namespace {

QString dataFolder()
{
    return QDir::cleanPath(qEnvironmentVariable("DUO_BULK_PROBE_DATA"));
}

std::atomic<bool> copiesFail = false;

// The real Trash would be full of the probe's files.
class BulkFileSystem : public core::platform::LocalTransferFileSystem
{
public:
    bool hasTrash(const QString &) override { return true; }
    bool moveToTrash(const QString &path, QString *detail, QString *where) override
    {
        const QString to = dataFolder() + QStringLiteral("/trash/%1").arg(m_count++);
        if (!rename(path, to, detail))
            return false;
        if (where)
            *where = to;
        return true;
    }

    core::platform::CopyResult copyFile(const QString &source, const QString &target,
                                        const core::platform::CopyBlockCallback &onBlock) override
    {
        if (!copiesFail)
            return LocalTransferFileSystem::copyFile(source, target, onBlock);
        core::platform::CopyResult result;
        result.status = core::platform::CopyStatus::ReadFailed;
        result.detail = QStringLiteral("The probe refuses.");
        return result;
    }

private:
    std::atomic<int> m_count{0};
};

// The clipboard of the system belongs to the user.
class BulkClipboard : public core::SystemClipboard
{
public:
    const QMimeData *data() const override { return m_data.get(); }
    void setData(std::unique_ptr<QMimeData> data) override { m_data = std::move(data); }
    void clear() override { m_data.reset(); }

    // The same files as another program puts them there: only what every program understands.
    void takeFromOther()
    {
        auto data = std::make_unique<QMimeData>();
        data->setUrls(m_data->urls());
        m_data = std::move(data);
    }

private:
    std::unique_ptr<QMimeData> m_data;
};

BulkClipboard *clipboard = nullptr;
class BulkProbe : public QObject
{
public:
    BulkProbe(MainWindow &window, core::TransferQueue &queue, core::PaneList &leftList, const QString &log)
        : QObject(&window)
        , m_window(window)
        , m_queue(queue)
        , m_leftList(leftList)
        , m_log(log)
    {
        if (!m_log.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            qWarning("bulk probe: cannot write %s", qPrintable(log));
        m_tick.setTimerType(Qt::PreciseTimer);
        m_tick.setInterval(5);
        connect(&m_tick, &QTimer::timeout, this, [this] { m_longest = std::max(m_longest, m_gap.restart()); });
        window.statusMessage()->installEventFilter(this);
        runAfterFirstPaint(window, [this] { QTimer::singleShot(500, this, [this] { run(); }); });
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::Paint && m_lineMs < 0 && m_clock.isValid()
            && !m_window.statusMessage()->shownText().isEmpty())
            m_lineMs = m_clock.elapsed();
        return false;
    }

private:
    void run()
    {
        const int files = qEnvironmentVariable("DUO_BULK_PROBE_FILES", QStringLiteral("100000")).toInt();
        for (const char *name : {"source", "copied", "moved", "trash", "cut", "retried"})
            QDir().mkpath(path(name));
        for (int i = 0; i < files; ++i) {
            if (i % 200 == 0)
                QCoreApplication::processEvents(); // the window goes on answering the system
            QFile file(path("source") + QStringLiteral("/file %1.txt").arg(i, 6, 10, QLatin1Char('0')));
            if (!file.open(QIODevice::WriteOnly) || file.write("DUO") != 3)
                log(QStringLiteral("cannot write %1").arg(file.fileName()));
        }
        if (qEnvironmentVariableIsSet("DUO_BULK_PROBE_KEEP")) {
            show("source", "copied", files);
            return;
        }
        show("source", "copied", files);
        measure(QStringLiteral("F5"), [this] { m_window.runTransfer(TransferAction::CopyToOtherPane); });
        show("source", "moved", files);
        measure(QStringLiteral("F6"), [this] { m_window.runTransfer(TransferAction::MoveToOtherPane); });
        show("moved", "source", files);
        measure(QStringLiteral("Delete"), [this] { m_window.runFileAction(FileAction::Delete); });
        const auto paste = [this] { m_window.runClipboardAction(ClipboardAction::Paste); };
        show("copied", "moved", files);
        m_window.runClipboardAction(ClipboardAction::Copy);
        show("source", "moved", 0);
        measure(QStringLiteral("Paste"), paste);
        clipboard->takeFromOther();
        show("moved", "cut", 0);
        measure(QStringLiteral("Paste from another program"), paste);
        show("moved", "cut", files);
        m_window.runClipboardAction(ClipboardAction::Cut);
        show("cut", "retried", 0);
        measure(QStringLiteral("Paste of a cut"), paste);
        show("cut", "retried", files);
        copiesFail = true;
        measure(QStringLiteral("F5, all refused"), [this] { m_window.runTransfer(TransferAction::CopyToOtherPane); });
        copiesFail = false;
        measure(QStringLiteral("Retry"), [this] { m_queue.retryFailed(m_queue.tasks().constLast().id); });
        QTimer::singleShot(200, qApp, &QCoreApplication::quit);
    }

    static QString path(const char *name) { return dataFolder() + QLatin1Char('/') + QLatin1String(name); }

    static void wait(int ms)
    {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    }

    // `from` in the active pane with all its files selected.
    void show(const char *from, const char *to, int files)
    {
        PaneWidget *left = m_window.pane(core::PaneSide::Left);
        m_window.pane(core::PaneSide::Right)->openFolder(path(to));
        left->openFolder(path(from)); // last: the pane opened in becomes the active one
        core::FileListModel *model = m_leftList.model();
        for (int i = 0; i < 300 && model->rowCount() != files; ++i)
            wait(100);
        wait(1500);
        model->selectAllRows();
        wait(500);
        if (left->selectedNames().size() != files)
            log(QStringLiteral("selected %1 of %2").arg(left->selectedNames().size()).arg(files));
    }

    void measure(const QString &what, const std::function<void()> &press)
    {
        m_lineMs = -1;
        m_longest = 0;
        m_tick.start();
        wait(200);
        m_longest = 0;
        m_gap.start();
        m_clock.start();
        press();
        const qint64 keyMs = m_clock.elapsed();
        const quint64 id = m_queue.tasks().isEmpty() ? 0 : m_queue.tasks().constLast().id;
        const auto until = [this, id](const auto &reached) {
            while (m_queue.task(id) && !reached(*m_queue.task(id)))
                wait(5);
            return std::exchange(m_longest, 0);
        };
        const qint64 preparing = until([this](const core::TransferTaskInfo &task) { return !task.counting && m_lineMs >= 0; });
        const qint64 preparedMs = m_clock.elapsed();
        const qint64 working = until([](const core::TransferTaskInfo &task) { return core::isFinishedTransferState(task.state); });
        const qint64 doneMs = m_clock.elapsed();
        wait(3000);
        m_tick.stop();
        const auto task = m_queue.task(id);
        log(QStringLiteral("%1: key %2 ms, line %3 ms, prepared %4 ms, done %5 ms (%6 objects, %7 failures); "
                           "longest gap: preparing %8 ms, working %9 ms, after %10 ms")
                .arg(what).arg(keyMs).arg(m_lineMs).arg(preparedMs).arg(doneMs)
                .arg(task ? task->doneObjects() : -1).arg(task ? task->failures.size() : -1)
                .arg(preparing).arg(working).arg(m_longest));
        m_clock.invalidate();
    }

    void log(const QString &line)
    {
        QTextStream(&m_log) << line << '\n';
        m_log.flush();
    }

    MainWindow &m_window;
    core::TransferQueue &m_queue;
    core::PaneList &m_leftList;
    QFile m_log;
    QTimer m_tick;
    QElapsedTimer m_gap;
    QElapsedTimer m_clock;
    qint64 m_longest = 0;
    qint64 m_lineMs = -1;
};

bool isOn()
{
    return !qEnvironmentVariable("DUO_BULK_PROBE").isEmpty() && !qEnvironmentVariable("DUO_BULK_PROBE_DATA").isEmpty();
}

} // namespace

std::shared_ptr<core::platform::TransferFileSystem> bulkProbeFileSystem()
{
    return isOn() ? std::make_shared<BulkFileSystem>() : nullptr;
}

core::SystemClipboard *bulkProbeClipboard()
{
    if (!isOn())
        return nullptr;
    static BulkClipboard probeClipboard;
    clipboard = &probeClipboard;
    return clipboard;
}

void installBulkProbe(MainWindow &window, core::TransferQueue &queue, core::PaneList &leftList)
{
    if (isOn())
        new BulkProbe(window, queue, leftList, qEnvironmentVariable("DUO_BULK_PROBE")); // owned by the window
}

} // namespace duo::app
