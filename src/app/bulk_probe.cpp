#include "bulk_probe.h"

#include <QAbstractItemView>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEvent>
#include <QEventLoop>
#include <QFile>
#include <QMetaEnum>
#include <QMimeData>
#include <QTextStream>
#include <QUrl>
#include <QtEndian>
#include <QDropEvent>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <functional>
#include <utility>

#include "after_first_paint.h"
#include "duo/core/list/file_list_model.h"
#include "duo/core/platform/clipboard_files.h"
#include "duo/core/platform/platform_os.h"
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

// A DROPFILES block, as Explorer gives it.
QByteArray windowsList(const QList<QUrl> &urls)
{
    QByteArray block(20, '\0');
    qToLittleEndian<quint32>(20, block.data());
    qToLittleEndian<quint32>(1, block.data() + 16);
    QString names;
    for (const QUrl &url : urls)
        names += QDir::toNativeSeparators(url.toLocalFile()) + QChar(u'\0');
    names += QChar(u'\0');
    QByteArray text(names.size() * 2, '\0');
    qToLittleEndian<char16_t>(names.utf16(), names.size(), text.data());
    return block + text;
}

std::unique_ptr<QMimeData> fromOther(const QList<QUrl> &urls)
{
    auto data = std::make_unique<QMimeData>();
    data->setUrls(urls);
    if (core::platform::currentOs() == core::platform::PlatformOs::Windows)
        data->setData(QLatin1String(core::platform::kWindowsFileList), windowsList(urls));
    return data;
}

// The clipboard of the system belongs to the user.
class BulkClipboard : public core::SystemClipboard
{
public:
    const QMimeData *data() const override { return m_data.get(); }
    void setData(std::unique_ptr<QMimeData> data) override { m_data = std::move(data); }
    void clear() override { m_data.reset(); }

    // The same files as another program puts them there: only what every program understands, and on
    // Windows the list of the system as the app reads it (task 031).
    void takeFromOther() { m_data = fromOther(m_data->urls()); }

private:
    std::unique_ptr<QMimeData> m_data;
};

BulkClipboard *clipboard = nullptr;

// DUO_BULK_PROBE_SLOW: in which event the window was when it did not answer for 100 ms or more (task 033).
// While a task works, the probe's 5 ms timer keeps events coming; a longer pause is the event before it.
class SlowEvents : public QObject
{
public:
    explicit SlowEvents(std::function<void(const QString &)> log) : m_log(std::move(log)) {}

    void start()
    {
        m_since.start();
        qApp->installEventFilter(this);
    }
    void stop() { qApp->removeEventFilter(this); }

protected:
    bool eventFilter(QObject *receiver, QEvent *event) override
    {
        const qint64 ms = m_since.restart();
        if (ms >= 100)
            m_log(QStringLiteral("  slow: %1 ms in %2 to %3")
                      .arg(ms)
                      .arg(QLatin1String(QMetaEnum::fromType<QEvent::Type>().valueToKey(m_type)),
                           QLatin1String(m_receiver)));
        m_type = event->type();
        m_receiver = receiver->metaObject()->className();
        return false;
    }

private:
    std::function<void(const QString &)> m_log;
    QElapsedTimer m_since;
    int m_type = 0;
    const char *m_receiver = "";
};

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
        // "paste": only the scenes from Paste on, with the files made where F5 would have put them (task 033).
        const bool pasteOnly = qEnvironmentVariable("DUO_BULK_PROBE_SCENES") == QLatin1String("paste");
        for (const char *name : {"source", "copied", "moved", "trash", "cut", "retried", "dropped"})
            QDir().mkpath(path(name));
        for (int i = 0; i < files; ++i) {
            if (i % 200 == 0)
                QCoreApplication::processEvents(); // the window goes on answering the system
            QFile file(path(pasteOnly ? "copied" : "source") + QStringLiteral("/file %1.txt").arg(i, 6, 10, QLatin1Char('0')));
            if (!file.open(QIODevice::WriteOnly) || file.write("DUO") != 3)
                log(QStringLiteral("cannot write %1").arg(file.fileName()));
        }
        if (qEnvironmentVariableIsSet("DUO_BULK_PROBE_KEEP")) {
            show("source", "copied", files);
            return;
        }
        if (!pasteOnly) {
            show("source", "copied", files);
            measure(QStringLiteral("F5"), [this] { m_window.runTransfer(TransferAction::CopyToOtherPane); });
            show("source", "moved", files);
            measure(QStringLiteral("F6"), [this] { m_window.runTransfer(TransferAction::MoveToOtherPane); });
            show("moved", "source", files);
            measure(QStringLiteral("Delete"), [this] { m_window.runFileAction(FileAction::Delete); });
        }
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
        measure(QStringLiteral("Retry"), [this] { m_queue.retryFailed(m_queue.tasks().constLast().id); }, false);
        show("copied", "dropped", files);
        QList<QUrl> urls;
        for (const QString &name : QDir(path("copied")).entryList(QDir::Files))
            urls << QUrl::fromLocalFile(path("copied") + QLatin1Char('/') + name);
        const std::unique_ptr<QMimeData> dragged = fromOther(urls);
        // The drag comes in long before the drop: it is timed on its own.
        QWidget *viewport = m_window.pane(core::PaneSide::Right)->currentView()->viewport();
        const QPointF at(viewport->width() / 2.0, viewport->height() - 5.0);
        const Qt::DropActions offered = Qt::DropActions(Qt::CopyAction) | Qt::MoveAction;
        QElapsedTimer in;
        in.start();
        QDragEnterEvent enter(at, offered, dragged.get(), Qt::LeftButton, Qt::ControlModifier);
        QCoreApplication::sendEvent(viewport, &enter);
        QDragMoveEvent move(at, offered, dragged.get(), Qt::LeftButton, Qt::ControlModifier);
        QCoreApplication::sendEvent(viewport, &move);
        log(QStringLiteral("Drag of another program comes in: %1 ms").arg(in.elapsed()));
        if (!move.isAccepted())
            log(QStringLiteral("the drag was refused"));
        measure(QStringLiteral("Drop from another program"), [&] {
            QDropEvent drop(at, offered, dragged.get(), Qt::NoButton, Qt::ControlModifier);
            QCoreApplication::sendEvent(viewport, &drop);
        });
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

    // `adds`: the key adds a task (Retry runs the same one again).
    void measure(const QString &what, const std::function<void()> &press, bool adds = true)
    {
        const quint64 before = m_queue.tasks().isEmpty() ? 0 : m_queue.tasks().constLast().id;
        m_lineMs = -1;
        m_longest = 0;
        m_tick.start();
        wait(200);
        m_longest = 0;
        m_gap.start();
        m_clock.start();
        if (m_slowOn)
            m_slow.start();
        press();
        const qint64 keyMs = m_clock.elapsed();
        // A long list of another program is read aside: its task comes a moment after the key (task 033).
        for (int i = 0; adds && i < 2000 && (m_queue.tasks().isEmpty() || m_queue.tasks().constLast().id == before); ++i)
            wait(1);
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
        m_slow.stop();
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
    const bool m_slowOn = qEnvironmentVariableIsSet("DUO_BULK_PROBE_SLOW");
    SlowEvents m_slow{[this](const QString &line) { log(line); }};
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

std::unique_ptr<core::SystemClipboard> bulkProbeClipboard()
{
    if (!isOn())
        return nullptr;
    auto made = std::make_unique<BulkClipboard>();
    clipboard = made.get();
    return made;
}

void installBulkProbe(MainWindow &window, core::TransferQueue &queue, core::PaneList &leftList)
{
    if (isOn())
        new BulkProbe(window, queue, leftList, qEnvironmentVariable("DUO_BULK_PROBE")); // owned by the window
}

} // namespace duo::app
