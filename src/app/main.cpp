#include <QApplication>
#include <QLocale>
#include <QTranslator>

#include <memory>

#include "font_warmup.h"
#include "main_window.h"
#include "start_workspace.h"
#include "startup_probe.h"
#include "titlebar_fonts.h"

int main(int argc, char* argv[])
{
#ifdef Q_OS_WIN
    // Startup time: Qt's default DirectWrite font database reads every installed font
    // when the first text is laid out (about 440 ms on a test PC with ~1500 fonts).
    // The documented GDI font engine option of the Windows platform plugin does not.
    // A QT_QPA_PLATFORM value set by the user still wins.
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "windows:fontengine=gdi");
    }
#endif

    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("DUO"));

    // The UI follows the system UI language; English when no translation matches.
    QTranslator translator;
    if (translator.load(QLocale::system(), QStringLiteral("duo"), QStringLiteral("_"),
                        QStringLiteral(":/i18n"))) {
        QCoreApplication::installTranslator(&translator);
    }

    // Windows: keeps a one-time scan of all installed fonts out of the first maximize
    // (see titlebar_fonts.h). Fallback when that is not possible: do the scan early in a
    // background thread (font_warmup.h).
    const bool titleBarFontsExact = duo::app::registerTitleBarFonts();

    // The window layout state lives in Core; the window only shows it.
    duo::core::WindowLayoutState layoutState(duo::app::createStartWorkspace());
    duo::app::MainWindow window(layoutState);
    duo::app::installStartupProbe(window);
    std::unique_ptr<duo::app::FontWarmup> fontWarmup;
    if (!titleBarFontsExact) {
        fontWarmup = std::make_unique<duo::app::FontWarmup>(window);
    }
    window.show();
    return QApplication::exec();
}
