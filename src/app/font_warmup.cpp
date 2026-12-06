#include "font_warmup.h"

#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QOperatingSystemVersion>
#include <QThread>
#include <QTimer>
#include <QWidget>

namespace duo::app {

FontWarmup::FontWarmup(QWidget& window)
{
#ifdef Q_OS_WIN
    window.installEventFilter(this);
#else
    Q_UNUSED(window);
#endif
}

FontWarmup::~FontWarmup()
{
    if (m_thread) {
        m_thread->wait();
    }
}

bool FontWarmup::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Paint) {
        watched->removeEventFilter(this);
        // Queued: start after this first paint has reached the screen.
        QTimer::singleShot(0, this, [this] { start(); });
    }
    return false;
}

void FontWarmup::start()
{
    // Not in startup-probe mode: there the app quits right after the first paint, so the
    // scan would only delay the exit (and, measured, the next start of the probe series).
    if (m_thread || qEnvironmentVariableIsSet("DUO_STARTUP_PROBE")) {
        return;
    }
    m_thread.reset(QThread::create([] {
        // Same request as QWindowsWindow::updateCustomTitlebar() in Qt 6.12.
        const bool windows11 = QOperatingSystemVersion::current() >= QOperatingSystemVersion::Windows11;
        QFont font(windows11 ? QStringLiteral("Segoe Fluent Icons") : QStringLiteral("Segoe MDL2 Assets"));
        font.setWeight(QFont::Thin);
        font.setHintingPreference(QFont::PreferFullHinting);
        // Loading the font engine runs the font match (and the one-time full font scan).
        (void)QFontMetrics(font).height();
    }));
    m_thread->setObjectName(QStringLiteral("FontWarmup"));
    m_thread->start(QThread::LowPriority);
}

} // namespace duo::app
