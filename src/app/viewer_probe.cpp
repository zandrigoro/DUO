#include "viewer_probe.h"

#include "after_first_paint.h"
#include "main_window.h"
#include "pane_widget.h"
#include "viewer.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QKeyEvent>
#include <QLabel>
#include <QScreen>
#include <QTextStream>
#include <QTimer>

namespace duo::app {

namespace {

void wait(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

void run(MainWindow &window, core::PaneList &list, core::WindowLayoutState &state, const QDir &dir)
{
    QFile log(dir.filePath(QStringLiteral("viewer.log")));
    if (!log.open(QIODevice::WriteOnly | QIODevice::Text))
        return;
    QTextStream out(&log);
    out << window.screen()->name() << " " << window.x() << " " << window.y() << Qt::endl;
    auto *source = window.pane(core::PaneSide::Left);
    auto *viewer = window.findChild<Viewer *>();
    const auto shot = [&](const QString &name) {
        wait(450);
        window.grab().save(dir.filePath(name + QStringLiteral(".png")));
    };
    const auto key = [&](Qt::Key code) {
        QKeyEvent press(QEvent::KeyPress, code, Qt::NoModifier, {}, true);
        QApplication::sendEvent(source->currentView(), &press);
    };
    state.setViewer(false);
    state.setActivePane(core::PaneSide::Left);
    source->openFolder(dir.filePath(QStringLiteral("Samples")));
    wait(800);
    list.model()->selectNames({QStringLiteral("Coast.png")}, Qt::CaseSensitive);
    state.setViewer(true);
    shot(QStringLiteral("picture"));
    QElapsedTimer elapsed;
    elapsed.start();
    list.model()->selectNames({QStringLiteral("Server.log")}, Qt::CaseSensitive);
    while (!viewer->textPainted() && elapsed.elapsed() < 5000)
        wait(1);
    out << "First log paint ms " << elapsed.elapsed() << " " << viewer->path() << Qt::endl;
    while (elapsed.elapsed() < 10000) {
        bool counting = false;
        for (const auto *label : viewer->findChildren<QLabel *>())
            counting |= label->text().startsWith(QStringLiteral("Counting"));
        if (!counting)
            break;
        wait(50);
    }
    shot(QStringLiteral("text"));
    list.model()->selectNames({QStringLiteral("Reports")}, Qt::CaseSensitive);
    shot(QStringLiteral("folder"));
    list.model()->selectNames({QStringLiteral("Invoice.pdf")}, Qt::CaseSensitive);
    shot(QStringLiteral("card"));

    state.setViewer(false);
    source->openFolder(dir.filePath(QStringLiteral("Mixed")));
    wait(1200);
    key(Qt::Key_Home);
    state.setViewer(true);
    wait(400);
    QElapsedTimer gap;
    qint64 longest = 0;
    QTimer tick;
    tick.setTimerType(Qt::PreciseTimer);
    QObject::connect(&tick, &QTimer::timeout, [&] { longest = qMax(longest, gap.restart()); });
    gap.start();
    tick.start(5);
    const int rows = list.model()->rowCount();
    out << "Rows " << rows << " from " << list.model()->focusedRow() << Qt::endl;
    QEventLoop loop;
    QTimer repeat;
    repeat.setTimerType(Qt::PreciseTimer);
    int keys = 0;
    QObject::connect(&repeat, &QTimer::timeout, [&] {
        key(Qt::Key_Down);
        if (++keys >= rows - 1)
            loop.quit();
    });
    repeat.start(33);
    loop.exec();
    repeat.stop();
    wait(200);
    tick.stop();
    out << "Last row " << list.model()->focusedRow() << " longest gap ms " << longest << Qt::endl;
    state.setViewer(false);
    source->openFolder(dir.filePath(QStringLiteral("Samples")));
    wait(500);
    list.model()->selectNames({QStringLiteral("Coast.png")}, Qt::CaseSensitive);
    state.setViewer(true);
    wait(600);
    longest = 0;
    gap.restart();
    tick.start(5);
    const auto original = window.size();
    for (int i = 0; i < 100; ++i) {
        window.resize(original.width() - 4 * qMin(i, 100 - i), original.height());
        wait(12);
    }
    tick.stop();
    out << "Resize longest gap ms " << longest << Qt::endl;
}

} // namespace

void installViewerProbe(MainWindow &window, core::PaneList &list, core::WindowLayoutState &state)
{
    const QString root = qEnvironmentVariable("DUO_VIEWER_PROBE");
    if (root.isEmpty())
        return;
    for (auto *screen : QApplication::screens()) {
        if (screen->name() != qEnvironmentVariable("DUO_VIEWER_SCREEN"))
            continue;
        state.setTheme(core::ThemeChoice::Dark);
        QRect frame(QPoint(), QSize(1280, 760).boundedTo(screen->availableGeometry().size() - QSize(50, 80)));
        frame.moveCenter(screen->availableGeometry().center());
        window.setGeometry(frame);
        runAfterFirstPaint(window, [&, root] {
            run(window, list, state, QDir(root));
            QApplication::quit();
        });
        return;
    }
    qFatal("Viewer probe screen missing");
}

} // namespace duo::app
