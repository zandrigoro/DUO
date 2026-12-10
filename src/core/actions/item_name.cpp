#include "duo/core/actions/item_name.h"

#include <QStringList>

namespace duo::core {

namespace {

// "con", "NUL.txt", "com1.tar.gz": the device whatever the extension.
bool isWindowsDevice(const QString &name)
{
    const QString base = name.section(QLatin1Char('.'), 0, 0).trimmed().toUpper();
    static const QStringList plain{QStringLiteral("CON"), QStringLiteral("PRN"), QStringLiteral("AUX"),
                                   QStringLiteral("NUL"), QStringLiteral("CONIN$"),
                                   QStringLiteral("CONOUT$")};
    if (plain.contains(base))
        return true;
    if (base.size() != 4 || !(base.startsWith(QLatin1String("COM")) || base.startsWith(QLatin1String("LPT"))))
        return false;
    const char16_t digit = base.at(3).unicode();
    return (digit >= u'1' && digit <= u'9') || digit == u'\u00B9' || digit == u'\u00B2' || digit == u'\u00B3';
}

} // namespace

NameCheck checkItemName(const QString &name, platform::NameRules rules)
{
    if (name.trimmed().isEmpty())
        return {NameProblem::Empty};
    const bool windows = rules == platform::NameRules::Windows;
    for (const QChar c : name) {
        const bool bad = c == QLatin1Char('/') || c.isNull()
                         || (windows && (c.unicode() < 32 || QStringLiteral("<>:\"\\|?*").contains(c)));
        if (bad)
            return {NameProblem::BadCharacter, c};
    }
    if (name == QLatin1String(".") || name == QLatin1String(".."))
        return {NameProblem::Reserved};
    if (windows && isWindowsDevice(name))
        return {NameProblem::Reserved};
    if (windows && (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' '))))
        return {NameProblem::EndsWithDotOrSpace};
    const qsizetype length = rules == platform::NameRules::Unix ? name.toUtf8().size() : name.size();
    if (length > 255)
        return {NameProblem::TooLong};
    return {};
}

bool isNameAllowed(const QString &name, platform::NameRules rules)
{
    const NameProblem problem = checkItemName(name, rules).problem;
    return problem == NameProblem::None
           || (problem == NameProblem::Empty && !name.isEmpty() && rules != platform::NameRules::Windows);
}

} // namespace duo::core
