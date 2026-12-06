#pragma once

#include "duo/core/model/tab.h"
#include "duo/core/model/target.h"
#include "duo/core/model/view_state.h"
#include "duo/core/model/workspace.h"

#include <QJsonObject>

#include <optional>

// JSON form of the model. A target is {"kind": "<kind>", <typed fields>}. Nothing is saved to
// disk here. The "from" functions return nothing when the JSON is not a valid model.
namespace duo::core::json {

QJsonObject toJson(const Target &target);
QJsonObject toJson(const ViewState &view);
QJsonObject toJson(const Tab &tab);
QJsonObject toJson(const TabSet &tabSet);
QJsonObject toJson(const PaneState &pane);
QJsonObject toJson(const Workspace &workspace);

std::optional<Target> targetFromJson(const QJsonObject &object);
std::optional<ViewState> viewStateFromJson(const QJsonObject &object);
std::optional<Tab> tabFromJson(const QJsonObject &object);
std::optional<TabSet> tabSetFromJson(const QJsonObject &object);
std::optional<PaneState> paneStateFromJson(const QJsonObject &object);
std::optional<Workspace> workspaceFromJson(const QJsonObject &object);

} // namespace duo::core::json
