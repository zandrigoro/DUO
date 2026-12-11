#include "duo/core/platform/file_templates.h"

#include "unix_open_command.h"

#include <QDir>

namespace duo::core::platform {

namespace {

constexpr int kWaitMs = 2000;

// `xdg-user-dir TEMPLATES`; it answers with the home folder when no Templates folder is set.
QString templatesFolder()
{
    const CommandAnswer answer = runCommand(QStringLiteral("xdg-user-dir"), {QStringLiteral("TEMPLATES")},
                                            CommandOutput::Out, kWaitMs);
    if (!answer.finished || answer.exitCode != 0)
        return {};
    const QString folder = QDir::cleanPath(answer.output.trimmed());
    if (folder.isEmpty() || folder == QDir::cleanPath(QDir::homePath()) || !QDir(folder).exists())
        return {};
    return folder;
}

} // namespace

std::unique_ptr<FileTemplates> createFileTemplates()
{
    return createFolderTemplates(templatesFolder());
}

} // namespace duo::core::platform
