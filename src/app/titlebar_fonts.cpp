#include "titlebar_fonts.h"

#include <QFontDatabase>
#include <QOperatingSystemVersion>
#include <QString>
#include <QStringList>

namespace duo::app {

#ifdef Q_OS_WIN

namespace {

// Qt's own style name for QFont::Thin; our fonts use the same name.
const QString kThin = QStringLiteral("Thin");

// Makes a Thin style available for `family`. Returns false when we ship no font for it.
bool ensureThinStyle(const QString& family)
{
    QString resource;
    if (family == QLatin1String("Segoe UI")) {
        resource = QStringLiteral(":/fonts/segoe-ui-thin.ttf");
    } else if (family == QLatin1String("Segoe Fluent Icons")) {
        resource = QStringLiteral(":/fonts/segoe-fluent-icons-thin.ttf");
    } else if (family == QLatin1String("Segoe MDL2 Assets")) {
        resource = QStringLiteral(":/fonts/segoe-mdl2-assets-thin.ttf");
    }

    // styles() loads the family's system styles first. This order matters: adding an
    // application font marks its family as loaded, so adding ours first would hide the
    // system's Regular/Bold styles of that family from Qt.
    const QStringList styles = QFontDatabase::styles(family);
    if (styles.contains(kThin)) {
        return true;
    }
    if (resource.isEmpty()) {
        return false;
    }
    QFontDatabase::addApplicationFont(resource);
    return QFontDatabase::styles(family).contains(kThin);
}

} // namespace

bool registerTitleBarFonts()
{
    // The same two families as QWindowsWindow::updateCustomTitlebar() in Qt 6.12.
    const QString messageFamily = QFontDatabase::systemFont(QFontDatabase::GeneralFont).family();
    const bool windows11 = QOperatingSystemVersion::current() >= QOperatingSystemVersion::Windows11;
    const QString iconFamily = windows11 ? QStringLiteral("Segoe Fluent Icons")
                                         : QStringLiteral("Segoe MDL2 Assets");
    const bool messageOk = ensureThinStyle(messageFamily);
    const bool iconOk = ensureThinStyle(iconFamily);
    return messageOk && iconOk;
}

#else

bool registerTitleBarFonts()
{
    return true;
}

#endif

} // namespace duo::app
