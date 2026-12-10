#include "duo/core/platform/default_app_launcher.h"

#include "unix_open_command.h"

#include <QFileInfo>

namespace duo::core::platform {

namespace {

constexpr int kWaitMs = 30000;

class MacDefaultAppLauncher final : public DefaultAppLauncher
{
public:
    OpenResult openPath(const QString &path) override
    {
        const QFileInfo info(path);
        if (info.exists() && !info.isReadable())
            return {OpenStatus::NoAccess};
        const CommandAnswer answer =
            runCommand(QStringLiteral("/usr/bin/open"), {path}, CommandOutput::Errors, kWaitMs);
        if (!answer.started)
            return {OpenStatus::Failed, answer.error};
        if (!answer.finished || answer.exitCode == 0)
            return {};
        // kLSApplicationNotFoundErr; the words for older systems.
        if (answer.output.contains(QLatin1String("-10814"))
            || answer.output.contains(QLatin1String("No application knows how to open")))
            return {OpenStatus::NoProgram};
        return {OpenStatus::Failed, answer.output.section(QLatin1Char('\n'), 0, 0)};
    }
};

} // namespace

std::unique_ptr<DefaultAppLauncher> createDefaultAppLauncher()
{
    return std::make_unique<MacDefaultAppLauncher>();
}

} // namespace duo::core::platform
