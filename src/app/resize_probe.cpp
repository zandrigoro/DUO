#include "resize_probe.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QHeaderView>
#include <QListView>
#include <QPointer>
#include <QResizeEvent>
#include <QTreeView>
#include <QWidget>
#include <QWindow>

#include <array>
#include <chrono>
#include <vector>

namespace duo::app {

namespace {

qint64 wallMicros()
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::microseconds>(now).count();
}

// The parts of a frame. Each event delivered inside the frame adds its own time (without the
// events it sends in turn) to one part.
enum Part {
    WindowResize,  // the native window's resize, own time: Qt's geometry work, backing store
    WindowPaint,   // the native window's paint, own time: repaint manager, background fills,
                   // flush of the backing store to the screen (the native present)
    Layout,        // resize, move and layout requests of widgets (layouts, resizeEvent())
    RowsLeft,      // paint of the left table's rows (its viewport)
    RowsRight,
    TilesLeft,     // paint of the left icon view's tiles (its viewport)
    TilesRight,
    HeaderLeft,    // paint of the left table's column header
    HeaderRight,
    PaintOther,    // paint of every other widget (bars, placeholders, frames, scroll bars)
    EventsOther,   // any other event delivered inside the frame
    PartCount
};

constexpr std::array<const char *, PartCount> kPartNames = {
    "win_resize", "win_paint", "layout", "rows_l", "rows_r", "tiles_l",
    "tiles_r", "header_l", "header_r", "paint_other", "events_other"};

// Left or right pane (PaneWidget sets the object names), -1 outside the panes.
int paneSide(const QWidget *widget)
{
    for (const QObject *o = widget; o; o = o->parent()) {
        if (o->objectName() == QLatin1String("paneLeft"))
            return 0;
        if (o->objectName() == QLatin1String("paneRight"))
            return 1;
    }
    return -1;
}

Part paintPart(const QWidget *widget)
{
    const int side = paneSide(widget);
    if (side >= 0) {
        const QObject *parent = widget->parent();
        if (qobject_cast<const QHeaderView *>(widget)
            || qobject_cast<const QHeaderView *>(parent))
            return side == 0 ? HeaderLeft : HeaderRight;
        if (const auto *tree = qobject_cast<const QTreeView *>(parent);
            tree && tree->viewport() == widget)
            return side == 0 ? RowsLeft : RowsRight;
        if (const auto *list = qobject_cast<const QListView *>(parent);
            list && list->viewport() == widget)
            return side == 0 ? TilesLeft : TilesRight;
    }
    return PaintOther;
}

class ProbeApplication : public QApplication
{
public:
    ProbeApplication(int &argc, char **argv, const QString &path)
        : QApplication(argc, argv)
        , m_file(path)
    {
        if (!m_file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            qWarning("resize probe: cannot write %s", qPrintable(m_file.fileName()));
        m_clock.start();
    }

    void watch(QWidget &window) { m_window = &window; }

    bool notify(QObject *receiver, QEvent *event) override
    {
        const QWindow *native = m_window ? m_window->windowHandle() : nullptr;
        const QEvent::Type type = event->type();
        const bool nativeEvent = native && receiver == native;
        const bool nativeResize = nativeEvent && type == QEvent::Resize;
        const bool nativePaint =
            nativeEvent && (type == QEvent::Expose || type == QEvent::UpdateRequest);

        if (nativeResize && !m_inFrame) {
            m_inFrame = true;
            m_frameStart = m_clock.nsecsElapsed();
            m_resizeNs = 0;
            m_parts.fill(0);
        }
        if (!m_inFrame)
            return QApplication::notify(receiver, event);

        const qint64 start = m_clock.nsecsElapsed();
        m_stack.push_back(0);
        const bool result = QApplication::notify(receiver, event);
        const qint64 total = m_clock.nsecsElapsed() - start;
        const qint64 own = total - m_stack.back();
        m_stack.pop_back();
        if (!m_stack.empty())
            m_stack.back() += total;

        Part part = EventsOther;
        if (nativeResize)
            part = WindowResize;
        else if (nativePaint)
            part = WindowPaint;
        else if (receiver->isWidgetType()) {
            if (type == QEvent::Paint)
                part = paintPart(static_cast<const QWidget *>(receiver));
            else if (type == QEvent::Resize || type == QEvent::Move
                     || type == QEvent::LayoutRequest)
                part = Layout;
        }
        m_parts[part] += own;

        if (nativeResize) {
            m_resizeNs += total;
            m_width = static_cast<QResizeEvent *>(event)->size().width();
        } else if (nativePaint && m_stack.empty()) {
            writeFrame(total);
            m_inFrame = false;
        }
        return result;
    }

private:
    void writeFrame(qint64 paintNs)
    {
        const auto ms = [](qint64 ns) { return QByteArray::number(ns / 1e6, 'f', 2); };
        QByteArray line = "frame " + QByteArray::number(wallMicros()) + ' '
                          + QByteArray::number(m_width) + ' '
                          + ms(m_clock.nsecsElapsed() - m_frameStart) + ' ' + ms(m_resizeNs)
                          + ' ' + ms(paintNs);
        for (int p = 0; p < PartCount; ++p)
            line += ' ' + QByteArray(kPartNames[p]) + '=' + ms(m_parts[p]);
        line += '\n';
        m_file.write(line);
        m_file.flush();
    }

    QPointer<QWidget> m_window;
    QFile m_file;
    QElapsedTimer m_clock;
    bool m_inFrame = false;
    qint64 m_frameStart = 0;
    qint64 m_resizeNs = 0;
    int m_width = 0;
    std::vector<qint64> m_stack; // per open event: time of the events it sent
    std::array<qint64, PartCount> m_parts{};
};

} // namespace

std::unique_ptr<QApplication> createApplication(int &argc, char **argv)
{
    const QString path = qEnvironmentVariable("DUO_RESIZE_PROBE");
    if (path.isEmpty())
        return std::make_unique<QApplication>(argc, argv);
    return std::make_unique<ProbeApplication>(argc, argv, path);
}

void installResizeProbe(QWidget &window)
{
    if (auto *probe = dynamic_cast<ProbeApplication *>(QCoreApplication::instance()))
        probe->watch(window);
}

} // namespace duo::app
