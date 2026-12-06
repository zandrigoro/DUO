#include "start_workspace.h"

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

core::Workspace createStartWorkspace()
{
    core::Workspace workspace;
    workspace.name = QCoreApplication::translate("duo::app::StartWorkspace", "Main");
    workspace.left = paneWithFolder(QDir::homePath());
    workspace.right = paneWithFolder(QDir::tempPath());
    return workspace;
}

} // namespace duo::app
