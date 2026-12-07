#include "start_workspace.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

#include <algorithm>

#include "duo/core/list/file_list_columns.h"

namespace duo::app {

namespace {

core::PaneState paneWithFolder(const QString &path, core::ViewMode mode, bool allColumns,
                               int tabs)
{
    core::ViewState view;
    view.mode = mode;
    if (allColumns) {
        view.columns = core::completeFileListColumns({});
        for (core::ColumnState &column : view.columns)
            column.visible = true;
    }
    core::TabSet set;
    set.tabs.emplace_back(core::FolderTarget{path}, view);
    QString parent = QFileInfo(path).absolutePath();
    if (parent.isEmpty())
        parent = path;
    for (int i = 1; i < tabs; ++i)
        set.tabs.emplace_back(core::FolderTarget{i % 2 == 1 ? parent : path}, view);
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
    const QCommandLineOption allColumns(QStringLiteral("all-columns"));
    const QCommandLineOption tree(QStringLiteral("tree"));
    const QCommandLineOption tabs(QStringLiteral("tabs"), QString(), QStringLiteral("count"));
    parser.addOptions({left, right, leftView, rightView, allColumns, tree, tabs});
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
            mode(rightView), parser.isSet(allColumns), parser.isSet(tree),
            std::clamp(parser.value(tabs).toInt(), 1, 500)};
}

core::Workspace createStartWorkspace(const StartFolders &folders)
{
    core::Workspace workspace;
    workspace.name = QCoreApplication::translate("duo::app::StartWorkspace", "Main");
    workspace.left = paneWithFolder(folders.left.isEmpty() ? QDir::homePath() : folders.left,
                                    folders.leftView, folders.allColumns, folders.tabs);
    workspace.right = paneWithFolder(folders.right.isEmpty() ? QDir::tempPath() : folders.right,
                                     folders.rightView, folders.allColumns, folders.tabs);
    workspace.left.tree.visible = folders.tree;
    workspace.right.tree.visible = folders.tree;
    return workspace;
}

} // namespace duo::app
