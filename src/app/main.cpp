#include <QApplication>
#include <QLocale>
#include <QTranslator>

#include "main_window.h"
#include "startup_probe.h"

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

    duo::app::MainWindow window;
    duo::app::installStartupProbe(window);
    window.show();
    return QApplication::exec();
}
