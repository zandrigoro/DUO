#include "startup_probe.h"

#include <QCoreApplication>
#include <QEvent>
#include <QFile>
#include <QTimer>
#include <QWidget>

#include <chrono>
#include <utility>

namespace duo::app {

namespace {

class FirstPaintFilter : public QObject
{
public:
    FirstPaintFilter(QWidget& window, QString path)
        : QObject(&window)
        , m_path(std::move(path))
    {
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Paint) {
            watched->removeEventFilter(this);
            // Queued: runs after this paint pass has been flushed to the screen.
            QTimer::singleShot(0, this, [this] { writeAndQuit(); });
        }
        return false;
    }

private:
    void writeAndQuit()
    {
        const auto now = std::chrono::system_clock::now().time_since_epoch();
        const auto micros = std::chrono::duration_cast<std::chrono::microseconds>(now).count();
        QFile file(m_path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            file.write(QByteArray::number(static_cast<qint64>(micros)));
        }
        QCoreApplication::quit();
    }

    QString m_path;
};

} // namespace

void installStartupProbe(QWidget& window)
{
    const QString path = qEnvironmentVariable("DUO_STARTUP_PROBE");
    if (path.isEmpty()) {
        return;
    }
    window.installEventFilter(new FirstPaintFilter(window, path));
}

} // namespace duo::app
