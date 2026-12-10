#include "duo/core/platform/default_app_launcher.h"

#include "unix_open_command.h"

#include <QFileInfo>

namespace duo::core::platform {

namespace {

// On a desktop xdg-open hands the file over and ends. Without one it runs the program itself:
// after this time it is taken as opened.
constexpr int kWaitMs = 5000;

// xdg-open only says "failed": asks whether the type of the file has a program at all.
bool hasNoProgram(const QString &path)
{
    const auto ask = [](const QStringList &question) {
        const CommandAnswer answer =
            runCommand(QStringLiteral("xdg-mime"), QStringList{QStringLiteral("query")} + question,
                       CommandOutput::Out, kWaitMs);
        return answer.finished && answer.exitCode == 0 ? answer.output : QString();
    };
    const QString type = ask({QStringLiteral("filetype"), path}).section(QLatin1Char(';'), 0, 0);
    return !type.isEmpty() && ask({QStringLiteral("default"), type}).isEmpty();
}

class LinuxDefaultAppLauncher final : public DefaultAppLauncher
{
public:
    OpenResult openPath(const QString &path) override
    {
        const QFileInfo info(path);
        if (info.exists() && !info.isReadable())
            return {OpenStatus::NoAccess};
        const QString program = QStringLiteral("xdg-open");
        const CommandAnswer answer = runCommand(program, {path}, CommandOutput::None, kWaitMs);
        if (!answer.started)
            return {OpenStatus::Failed, QStringLiteral("%1: %2").arg(program, answer.error)};
        if (!answer.finished || answer.exitCode == 0)
            return {};
        // 2: no such file; 3: no tool to open it with; 4: the tool failed.
        if (answer.exitCode == 2 && !info.exists())
            return {OpenStatus::Missing};
        if (answer.exitCode == 3 || hasNoProgram(path))
            return {OpenStatus::NoProgram};
        return {OpenStatus::Failed, QStringLiteral("%1: %2").arg(program).arg(answer.exitCode)};
    }
};

} // namespace

std::unique_ptr<DefaultAppLauncher> createDefaultAppLauncher()
{
    return std::make_unique<LinuxDefaultAppLauncher>();
}

} // namespace duo::core::platform
