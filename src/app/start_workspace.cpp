#include "start_workspace.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>

namespace duo::app {

namespace {

core::PaneState paneWithFolder(const QString &path)
{
    core::TabSet set;
    set.tabs.emplace_back(core::FolderTarget{path});
    core::PaneState pane;
    pane.tabSets.push_back(std::move(set));
    return pane;
}

} // namespace

StartFolders parseStartFolders(const QStringList &arguments)
{
    QCommandLineParser parser;
    const QCommandLineOption left(QStringLiteral("left"), QString(), QStringLiteral("path"));
    const QCommandLineOption right(QStringLiteral("right"), QString(), QStringLiteral("path"));
    parser.addOption(left);
    parser.addOption(right);
    // parse(), not process(): unknown options are ignored, no message box, no exit.
    parser.parse(arguments);
    const auto absolute = [](const QString &path) {
        return path.isEmpty() ? QString() : QDir::cleanPath(QDir().absoluteFilePath(path));
    };
    return {absolute(parser.value(left)), absolute(parser.value(right))};
}

core::Workspace createStartWorkspace(const StartFolders &folders)
{
    core::Workspace workspace;
    workspace.name = QCoreApplication::translate("duo::app::StartWorkspace", "Main");
    workspace.left = paneWithFolder(folders.left.isEmpty() ? QDir::homePath() : folders.left);
    workspace.right = paneWithFolder(folders.right.isEmpty() ? QDir::tempPath() : folders.right);
    return workspace;
}

} // namespace duo::app
