#pragma once

#include "duo/core/model/tab.h"
#include "duo/core/model/target.h"
#include "duo/core/model/view_state.h"
#include "duo/core/model/workspace.h"

#include <QJsonObject>

#include <optional>

// JSON form of the model. A target is {"kind": "<kind>", <typed fields>}. Nothing is saved to
// disk here (see state/state_store.h). The "from" functions return nothing when the JSON is
// not a valid model: a required field (a target's kind and parameters, a tab's target, a tab
// set's tabs, a pane's tab sets, both panes) is missing, or any field has the wrong type.
// Other missing fields get their defaults (a new id, the default view, an empty tree, no
// closed tabs), so an older or hand-edited file still loads. Unknown fields are ignored.
// The back / forward history and the availability of a tab are never written.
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
