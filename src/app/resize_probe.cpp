#include "resize_probe.h"

#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QResizeEvent>
#include <QWidget>
#include <QWindow>

#include <chrono>
#include <utility>

namespace duo::app {

namespace {

qint64 wallMicros()
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::microseconds>(now).count();
}

// Watches the native window of the main window (QWindow): its resize and paint events are
// where Qt lays out and paints all widgets for a new size. The filter handles those events
// itself to time them, then stops them (the same handler call Qt would make next).
class ResizeFrameFilter : public QObject
{
public:
    ResizeFrameFilter(QWidget &window, QString path)
        : QObject(&window)
        , m_window(window)
        , m_file(std::move(path))
    {
        if (!m_file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            qWarning("resize probe: cannot write %s", qPrintable(m_file.fileName()));
        m_window.installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == &m_window) {
            // The native window exists from the first show on.
            if (event->type() == QEvent::Show && !m_native && m_window.windowHandle()) {
                m_native = m_window.windowHandle();
                m_native->installEventFilter(this);
            }
            return false;
        }
        if (watched != m_native || m_inHandler)
            return false;
        const QEvent::Type type = event->type();
        const bool resize = type == QEvent::Resize;
        const bool paint = type == QEvent::Expose || type == QEvent::UpdateRequest;
        if (!resize && !paint)
            return false;

        QElapsedTimer handling;
        handling.start();
        if (resize && !m_frame.isValid()) {
            m_frame.start();
            m_resizeNs = 0;
        }
        m_inHandler = true;
        static_cast<QObject *>(m_native)->event(event); // QWindow::event is protected
        m_inHandler = false;
        const qint64 ns = handling.nsecsElapsed();
        if (resize) {
            m_resizeNs += ns;
            m_width = static_cast<QResizeEvent *>(event)->size().width();
        } else if (m_frame.isValid()) {
            const QByteArray line = "frame " + QByteArray::number(wallMicros()) + ' '
                                    + QByteArray::number(m_width) + ' '
                                    + QByteArray::number(m_frame.nsecsElapsed() / 1e6, 'f', 2) + ' '
                                    + QByteArray::number(m_resizeNs / 1e6, 'f', 2) + ' '
                                    + QByteArray::number(ns / 1e6, 'f', 2) + '\n';
            m_file.write(line);
            m_file.flush();
            m_frame.invalidate();
        }
        return true;
    }

private:
    QWidget &m_window;
    QWindow *m_native = nullptr;
    QFile m_file;
    QElapsedTimer m_frame;
    qint64 m_resizeNs = 0;
    int m_width = 0;
    bool m_inHandler = false;
};

} // namespace

void installResizeProbe(QWidget &window)
{
    const QString path = qEnvironmentVariable("DUO_RESIZE_PROBE");
    if (path.isEmpty())
        return;
    new ResizeFrameFilter(window, path);
}

} // namespace duo::app
