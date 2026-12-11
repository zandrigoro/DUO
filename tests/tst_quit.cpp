// Task 034: DUO closes cleanly. Starts the real program (its quit probe drives the window), closes it
// and checks the exit code, the saved state and what is left in the target folder: a plain close, a
// close with a copy still running (both answers of the question), and, on Windows, the end of the session.
// Windows and macOS use their own window system (the crash on quit came from Windows' own part of Qt);
// Linux has no screen in CI and uses Qt's "offscreen" platform.

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include "test_support.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

constexpr int kRunMs = 90000;
constexpr qint64 kSlowBytes = 6 * 1024 * 1024; // 30 ms for each 64 KiB: about 3 s

#ifdef Q_OS_WIN
// The windows of the process, to send them what Windows sends at the end of the session.
QList<HWND> windowsOf(qint64 pid)
{
    struct Search
    {
        DWORD pid;
        QList<HWND> found;
    } search{static_cast<DWORD>(pid), {}};
    EnumWindows(
        [](HWND window, LPARAM data) -> BOOL {
            auto *search = reinterpret_cast<Search *>(data);
            DWORD owner = 0;
            GetWindowThreadProcessId(window, &owner);
            if (owner == search->pid)
                search->found << window;
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    return search.found;
}
#endif

} // namespace

class TestQuit : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        QVERIFY(QDir(m_dir->path()).mkpath(QStringLiteral("src")));
        QVERIFY(QDir(m_dir->path()).mkpath(QStringLiteral("dst")));
        QVERIFY(QDir(m_dir->path()).mkpath(QStringLiteral("panel")));
        // Real bytes, not a sparse file: the copy of Linux skips holes, and a hole is copied at once.
        const QByteArray filled(3 * 1024 * 1024, 'd');
        for (const char *name : {"slow-a.bin", "slow-b.bin"}) // for the panel: about 1.4 s each
            QVERIFY(write(src(name), filled));
        QVERIFY(write(src("small.txt"), "small"));
        QVERIFY(write(src("paste.txt"), "paste"));
        QVERIFY(write(src("slow.bin"), filled + filled));
    }

    void plainClose()
    {
        QProcess duo;
        start(duo, QStringLiteral("plain"));
        finish(duo);
        QCOMPARE(dstNames(), (QStringList{QStringLiteral("paste.txt"), QStringLiteral("small.txt")}));
    }

    void closeWhileCopyingStop()
    {
        QProcess duo;
        start(duo, QStringLiteral("stop"));
        finish(duo);
        QVERIFY2(log().contains(QStringLiteral("asked: ")), qPrintable(log()));
        QVERIFY2(log().contains(QStringLiteral("PASS Stop and close: the copy stopped")), qPrintable(log()));
        QVERIFY2(log().contains(QStringLiteral("PASS Stop and close: the window closed")), qPrintable(log()));
        // Stopped as Cancel does: no part of "slow.bin" under its name or a temporary one.
        QCOMPARE(dstNames(), (QStringList{QStringLiteral("paste.txt"), QStringLiteral("small.txt")}));
    }

    void closeWhileCopyingKeep()
    {
        QProcess duo;
        start(duo, QStringLiteral("keep"));
        finish(duo);
        QVERIFY2(log().contains(QStringLiteral("PASS Don't close: DUO stays open")), qPrintable(log()));
        QVERIFY2(log().contains(QStringLiteral("PASS the copy went on to its end")), qPrintable(log()));
        QCOMPARE(dstNames(),
                 (QStringList{QStringLiteral("paste.txt"), QStringLiteral("slow.bin"), QStringLiteral("small.txt")}));
        QCOMPARE(QFileInfo(m_dir->filePath(QStringLiteral("dst/slow.bin"))).size(), kSlowBytes);
    }

    void endOfSession()
    {
#ifdef Q_OS_WIN
        QProcess duo;
        start(duo, QStringLiteral("endsession"));
        QElapsedTimer clock;
        clock.start();
        while (!log().contains(QStringLiteral("running")) && clock.elapsed() < kRunMs
               && duo.state() == QProcess::Running)
            QThread::msleep(20);
        QVERIFY2(log().contains(QStringLiteral("running")), qPrintable(log()));
        // As Windows does at shutdown: it asks every window, then tells them the session ends.
        const QList<HWND> windows = windowsOf(duo.processId());
        QVERIFY(!windows.isEmpty());
        for (HWND window : windows) {
            DWORD_PTR answer = 0;
            SendMessageTimeoutW(window, WM_QUERYENDSESSION, 0, ENDSESSION_CLOSEAPP, SMTO_ABORTIFHUNG, 5000, &answer);
        }
        for (HWND window : windows)
            SendMessageTimeoutW(window, WM_ENDSESSION, TRUE, ENDSESSION_CLOSEAPP, SMTO_ABORTIFHUNG, 5000, nullptr);
        finish(duo);
        QCOMPARE(dstNames(), (QStringList{QStringLiteral("paste.txt"), QStringLiteral("small.txt")}));
#else
        QSKIP("WM_QUERYENDSESSION and WM_ENDSESSION are messages of Windows");
#endif
    }

private:
    QString src(const char *name) const { return m_dir->filePath(QStringLiteral("src/") + QString::fromUtf8(name)); }
    QString stateFile() const { return m_dir->filePath(QStringLiteral("state.json")); }
    QString logFile() const { return m_dir->filePath(QStringLiteral("quit.log")); }
    static bool write(const QString &path, const QByteArray &data)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    }
    QString log() const
    {
        QFile file(logFile());
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
    }
    QStringList dstNames() const
    {
        return QDir(m_dir->filePath(QStringLiteral("dst"))).entryList(QDir::Files | QDir::Hidden, QDir::Name);
    }

    void start(QProcess &duo, const QString &scene)
    {
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("DUO_QUIT_PROBE"), logFile());
        environment.insert(QStringLiteral("DUO_QUIT_PROBE_SCENE"), scene);
        environment.insert(QStringLiteral("DUO_LANG"), QStringLiteral("en"));
        if (duo::tests::isLinux())
            environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
        duo.setProcessEnvironment(environment);
        duo.setProcessChannelMode(QProcess::ForwardedChannels);
        duo.start(QStringLiteral(DUO_PROGRAM),
                  {QStringLiteral("--left"), m_dir->filePath(QStringLiteral("src")), QStringLiteral("--right"),
                   m_dir->filePath(QStringLiteral("dst")), QStringLiteral("--state"), stateFile()});
        QVERIFY2(duo.waitForStarted(), qPrintable(duo.errorString()));
    }

    // DUO ended by itself with 0, the probe saw nothing wrong, and the saved state is whole.
    void finish(QProcess &duo)
    {
        const bool ended = duo.waitForFinished(kRunMs);
        if (!ended)
            duo.kill();
        qInfo().noquote() << log();
        QVERIFY2(ended, "DUO did not end");
        QCOMPARE(duo.exitStatus(), QProcess::NormalExit);
        QCOMPARE(duo.exitCode(), 0);
        QVERIFY2(!log().contains(QStringLiteral("FAIL")), qPrintable(log()));
        QVERIFY2(log().contains(QStringLiteral("PASS pasted")), qPrintable(log()));
        QVERIFY2(log().contains(QStringLiteral("PASS the panel opened")), qPrintable(log()));
        QFile state(stateFile());
        QVERIFY(state.open(QIODevice::ReadOnly));
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(state.readAll(), &error);
        QVERIFY2(error.error == QJsonParseError::NoError, qPrintable(error.errorString()));
        QVERIFY(document.object().contains(QStringLiteral("workspace")));
        QVERIFY(document.object().contains(QStringLiteral("window")));
    }

    std::unique_ptr<QTemporaryDir> m_dir;
};

QTEST_GUILESS_MAIN(TestQuit)

#include "tst_quit.moc"
