#include "start_workspace.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>

namespace duo::app {

namespace {

core::PaneState paneWithFolder(const QString &path, core::ViewMode mode)
{
    core::ViewState view;
    view.mode = mode;
    core::TabSet set;
    set.tabs.emplace_back(core::FolderTarget{path}, view);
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
    const QCommandLineOption leftView(QStringLiteral("left-view"), QString(),
                                      QStringLiteral("mode"));
    const QCommandLineOption rightView(QStringLiteral("right-view"), QString(),
                                       QStringLiteral("mode"));
    parser.addOptions({left, right, leftView, rightView});
    // parse(), not process(): unknown options are ignored, no message box, no exit.
    parser.parse(arguments);
    const auto absolute = [](const QString &path) {
        return path.isEmpty() ? QString() : QDir::cleanPath(QDir().absoluteFilePath(path));
    };
    const auto mode = [&](const QCommandLineOption &option) {
        return parser.value(option) == QLatin1String("icons") ? core::ViewMode::Icons
                                                              : core::ViewMode::Table;
    };
    return {absolute(parser.value(left)), absolute(parser.value(right)), mode(leftView),
            mode(rightView)};
}

core::Workspace createStartWorkspace(const StartFolders &folders)
{
    core::Workspace workspace;
    workspace.name = QCoreApplication::translate("duo::app::StartWorkspace", "Main");
    workspace.left = paneWithFolder(folders.left.isEmpty() ? QDir::homePath() : folders.left,
                                    folders.leftView);
    workspace.right = paneWithFolder(folders.right.isEmpty() ? QDir::tempPath() : folders.right,
                                     folders.rightView);
    return workspace;
}

} // namespace duo::app
