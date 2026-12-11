#include "quit_probe.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLabel>
#include <QMimeData>
#include <QPushButton>
#include <QTextStream>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <functional>

#include "main_window.h"
#include "pane_widget.h"
#include "quit_question.h"
#include "transfers_panel.h"

namespace duo::app {

namespace {

constexpr int kStepMs = 20;
constexpr int kGiveUpMs = 60000;

bool isOn()
{
    return !qEnvironmentVariable("DUO_QUIT_PROBE").isEmpty();
}

class SlowFileSystem : public core::platform::LocalTransferFileSystem
{
public:
    static constexpr qint64 kBlockBytes = 64 * 1024;
    static constexpr qint64 kBlockMs = 30;

    SlowFileSystem() : LocalTransferFileSystem(kBlockBytes, false) {}

    core::platform::CopyResult copyFile(const QString &source, const QString &target,
                                        const core::platform::CopyBlockCallback &onBlock) override
    {
        if (!QFileInfo(source).fileName().startsWith(QLatin1String("slow")))
            return LocalTransferFileSystem::copyFile(source, target, onBlock);
        // The system may tell of more than one block at a time (Windows: about 1 MB): the wait follows the bytes.
        return LocalTransferFileSystem::copyFile(source, target, [&onBlock](qint64 bytes) {
            QThread::msleep(static_cast<unsigned long>(std::max<qint64>(1, bytes / kBlockBytes) * kBlockMs));
            return onBlock(bytes);
        });
    }
};

class MemoryClipboard : public core::SystemClipboard
{
public:
    const QMimeData *data() const override { return m_data.get(); }
    void setData(std::unique_ptr<QMimeData> data) override { m_data = std::move(data); }
    void clear() override { m_data.reset(); }

private:
    std::unique_ptr<QMimeData> m_data;
};

// Steps one after another; each waits until its condition holds.
class QuitProbe : public QObject
{
public:
    QuitProbe(MainWindow &window, core::TransferQueue &queue, core::WindowLayoutState &state)
        : QObject(&window)
        , m_window(window)
        , m_queue(queue)
        , m_state(state)
        , m_log(qEnvironmentVariable("DUO_QUIT_PROBE"))
        , m_scene(qEnvironmentVariable("DUO_QUIT_PROBE_SCENE"))
    {
        if (!m_log.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            qWarning("The quit probe cannot write its log");
        connect(&m_timer, &QTimer::timeout, this, &QuitProbe::step);
        m_timer.start(kStepMs);
        m_clock.start();
        QTimer::singleShot(0, this, [this] { m_window.showMinimized(); }); // nothing in front of the user
        if (!qEnvironmentVariable("DUO_QUIT_PROBE_SHOT").isEmpty())
            m_state.setTheme(core::ThemeChoice::Dark); // the pictures of the repository are dark
        buildSteps();
    }

private:
    void write(const QString &line)
    {
        m_log.write(line.toUtf8() + '\n');
        m_log.flush();
    }
    void check(bool ok, const QString &what) { write((ok ? QStringLiteral("PASS ") : QStringLiteral("FAIL ")) + what); }

    PaneWidget *left() const { return m_window.pane(core::PaneSide::Left); }
    PaneWidget *right() const { return m_window.pane(core::PaneSide::Right); }
    QString source(const char *name) const { return QDir(left()->shownFolder()).filePath(QString::fromUtf8(name)); }
    QString target(const char *name) const { return QDir(right()->shownFolder()).filePath(QString::fromUtf8(name)); }
    bool idle() const { return !m_queue.hasActiveTasks(); }
    // The slow copy works and has written a part.
    bool slowRunning() const
    {
        for (const core::TransferTaskInfo &task : m_queue.tasks()) {
            if (task.state == core::TransferState::Running && task.doneBytes > 0)
                return true;
        }
        return false;
    }

    // Each step: the action, then the condition the next one waits for.
    struct Step
    {
        std::function<void()> act;
        std::function<bool()> done;
    };

    void buildSteps()
    {
        m_steps << Step{[] {}, [this] { return !left()->shownFolder().isEmpty() && !right()->shownFolder().isEmpty(); }};
        m_steps << Step{[this] { m_queue.add(core::TransferKind::Copy, {source("small.txt")}, right()->shownFolder()); },
                        [this] { return idle() && QFile::exists(target("small.txt")); }};
        m_steps << Step{[this] {
                            check(QFile::exists(target("small.txt")), QStringLiteral("a copy started and finished"));
                            m_state.setActivePane(core::PaneSide::Left);
                            left()->selectNamesWhenShown({QStringLiteral("paste.txt")});
                        },
                        [this] { return left()->selectedNames() == QStringList{QStringLiteral("paste.txt")}; }};
        m_steps << Step{[this] {
                            m_window.runClipboardAction(ClipboardAction::Copy);
                            m_state.setActivePane(core::PaneSide::Right);
                            m_window.runClipboardAction(ClipboardAction::Paste);
                        },
                        [this] { return idle() && QFile::exists(target("paste.txt")); }};
        // The panel opens for two tasks or more: two slow copies into the folder "panel" beside the right one.
        m_steps << Step{[this] {
                            check(QFile::exists(target("paste.txt")), QStringLiteral("pasted"));
                            const QString panel = QDir(right()->shownFolder()).filePath(QStringLiteral("../panel"));
                            m_queue.add(core::TransferKind::Copy, {source("slow-a.bin")}, QDir::cleanPath(panel));
                            m_queue.add(core::TransferKind::Copy, {source("slow-b.bin")}, QDir::cleanPath(panel));
                        },
                        [this] { return m_window.transfersPanel()->toggleShown() || idle(); }};
        m_steps << Step{[this] {
                            if (!m_window.transfersPanel()->isOpen() && m_window.transfersPanel()->toggleShown())
                                m_window.transfersPanel()->toggle();
                            check(m_window.transfersPanel()->isOpen(), QStringLiteral("the panel opened"));
                        },
                        [this] { return idle(); }};
        if (m_scene == QLatin1String("plain")) {
            m_steps << Step{[this] { close(); }, [] { return false; }};
            return;
        }
        m_steps << Step{[this] { m_queue.add(core::TransferKind::Copy, {source("slow.bin")}, right()->shownFolder()); },
                        [this] { return slowRunning(); }};
        if (m_scene == QLatin1String("endsession")) {
            m_steps << Step{[this] { write(QStringLiteral("running")); }, [] { return false; }};
            return;
        }
        if (m_scene == QLatin1String("stop")) {
            // The question is answered inside close(); when close() returns, the tasks have stopped and the window
            // has closed. DUO quits then, but not always at once: on macOS the quit goes through the system and
            // comes after the next tick. So nothing follows; DUO not ending is caught by the give-up time.
            m_steps << Step{[this] {
                                answer(true);
                                close();
                                check(idle(), QStringLiteral("Stop and close: the copy stopped"));
                                check(!m_window.isVisible(), QStringLiteral("Stop and close: the window closed"));
                            },
                            [] { return false; }};
            return;
        }
        m_steps << Step{[this] {
                            answer(false);
                            close();
                            check(m_window.isVisible(), QStringLiteral("Don't close: DUO stays open"));
                            check(!idle(), QStringLiteral("Don't close: the copy goes on"));
                        },
                        [this] { return idle(); }};
        m_steps << Step{[this] {
                            check(QFile::exists(target("slow.bin"))
                                      && QFileInfo(target("slow.bin")).size() == QFileInfo(source("slow.bin")).size(),
                                  QStringLiteral("the copy went on to its end"));
                            // Nothing runs now: no question. Were there one, it is a failure, and it is answered.
                            QTimer::singleShot(200, this, [this] {
                                if (QuitQuestion *question = m_window.quitQuestion()) {
                                    check(false, QStringLiteral("asked again with nothing running"));
                                    question->stopButton()->click();
                                }
                            });
                            close();
                        },
                        [] { return false; }};
    }

    // The question comes in close(); it is answered from its own event loop.
    void answer(bool stop)
    {
        QTimer::singleShot(kStepMs, this, [this, stop] { answerWhenAsked(stop); });
    }
    void answerWhenAsked(bool stop)
    {
        QuitQuestion *question = m_window.quitQuestion();
        if (!question) {
            if (m_clock.elapsed() < kGiveUpMs)
                QTimer::singleShot(kStepMs, this, [this, stop] { answerWhenAsked(stop); });
            return;
        }
        check(question->keepButton()->isDefault(), QStringLiteral("asked: \"Don't close\" is the default"));
        if (const QString shot = qEnvironmentVariable("DUO_QUIT_PROBE_SHOT"); !shot.isEmpty())
            question->grab().save(shot);
        write(QStringLiteral("asked: ") + question->findChild<QLabel *>()->text());
        (stop ? question->stopButton() : question->keepButton())->click();
    }

    void close()
    {
        write(QStringLiteral("closing"));
        m_window.close();
    }

    void step()
    {
        if (m_clock.elapsed() > kGiveUpMs) {
            check(false, QStringLiteral("a step did not end in time: %1").arg(QString::number(m_next)));
            m_timer.stop();
            QCoreApplication::exit(3);
            return;
        }
        if (m_next > 0 && !m_steps[m_next - 1].done())
            return;
        if (m_next >= m_steps.size())
            return;
        m_timer.stop(); // an action may wait in a loop of its own (the question)
        m_steps[m_next++].act();
        m_timer.start(kStepMs);
    }

    MainWindow &m_window;
    core::TransferQueue &m_queue;
    core::WindowLayoutState &m_state;
    QFile m_log;
    QString m_scene;
    QTimer m_timer;
    QElapsedTimer m_clock;
    QList<Step> m_steps;
    qsizetype m_next = 0;
};

} // namespace

void installQuitProbe(MainWindow &window, core::TransferQueue &queue, core::WindowLayoutState &state)
{
    if (isOn())
        new QuitProbe(window, queue, state); // owned by the window
}

std::shared_ptr<core::platform::TransferFileSystem> quitProbeFileSystem()
{
    return isOn() ? std::make_shared<SlowFileSystem>() : nullptr;
}

std::unique_ptr<core::SystemClipboard> quitProbeClipboard()
{
    return isOn() ? std::make_unique<MemoryClipboard>() : nullptr;
}

} // namespace duo::app
