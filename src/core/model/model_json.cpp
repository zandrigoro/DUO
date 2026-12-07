#include "duo/core/model/model_json.h"

#include <QJsonArray>
#include <QJsonValue>

#include <array>
#include <utility>

namespace duo::core::json {

namespace {

// Names used in JSON for enum values. One table per enum, so writing and reading agree.
template <typename E, std::size_t N>
using Names = std::array<std::pair<E, QLatin1StringView>, N>;

constexpr Names<TargetKind, 6> kTargetKinds{{
    {TargetKind::Folder, QLatin1StringView("folder")},
    {TargetKind::Search, QLatin1StringView("search")},
    {TargetKind::Collection, QLatin1StringView("collection")},
    {TargetKind::File, QLatin1StringView("file")},
    {TargetKind::Application, QLatin1StringView("application")},
    {TargetKind::Url, QLatin1StringView("url")},
}};

constexpr Names<ViewMode, 2> kViewModes{{
    {ViewMode::Table, QLatin1StringView("table")},
    {ViewMode::Icons, QLatin1StringView("icons")},
}};

constexpr Names<SortDirection, 2> kSortDirections{{
    {SortDirection::Ascending, QLatin1StringView("ascending")},
    {SortDirection::Descending, QLatin1StringView("descending")},
}};

template <typename E, std::size_t N>
QString nameOf(const Names<E, N> &names, E value)
{
    for (const auto &[e, name] : names) {
        if (e == value)
            return QString(name);
    }
    return {};
}

template <typename E, std::size_t N>
std::optional<E> valueOf(const Names<E, N> &names, const QJsonValue &json)
{
    if (!json.isString())
        return std::nullopt;
    const QString text = json.toString();
    for (const auto &[e, name] : names) {
        if (text == name)
            return e;
    }
    return std::nullopt;
}

QJsonArray toArray(const QStringList &list)
{
    return QJsonArray::fromStringList(list);
}

std::optional<QStringList> stringList(const QJsonValue &json)
{
    if (!json.isArray())
        return std::nullopt;
    QStringList result;
    for (const QJsonValue &item : json.toArray()) {
        if (!item.isString())
            return std::nullopt;
        result.append(item.toString());
    }
    return result;
}

std::optional<QString> string(const QJsonObject &object, QLatin1StringView key)
{
    const QJsonValue value = object.value(key);
    if (!value.isString())
        return std::nullopt;
    return value.toString();
}

std::optional<int> integer(const QJsonObject &object, QLatin1StringView key)
{
    const QJsonValue value = object.value(key);
    if (!value.isDouble())
        return std::nullopt;
    return value.toInt();
}

std::optional<bool> boolean(const QJsonObject &object, QLatin1StringView key)
{
    const QJsonValue value = object.value(key);
    if (!value.isBool())
        return std::nullopt;
    return value.toBool();
}

std::optional<QUuid> uuid(const QJsonObject &object, QLatin1StringView key)
{
    const auto text = string(object, key);
    if (!text)
        return std::nullopt;
    const QUuid id = QUuid::fromString(*text);
    if (id.isNull())
        return std::nullopt;
    return id;
}

// A field that may be missing (then `fallback`) but, when present, must have the right type.
// Returns nothing only for a wrong type. Used for fields that later versions added or that
// have an obvious default, so an older or hand-edited file still loads.
template <typename T, typename Read>
std::optional<T> orDefault(const QJsonObject &object, QLatin1StringView key, T fallback,
                           Read read)
{
    if (!object.contains(key))
        return fallback;
    return read(object, key);
}

std::optional<QString> optionalString(const QJsonObject &o, QLatin1StringView key,
                                      const QString &fallback = {})
{
    return orDefault<QString>(o, key, fallback, string);
}

std::optional<int> optionalInteger(const QJsonObject &o, QLatin1StringView key, int fallback)
{
    return orDefault<int>(o, key, fallback, integer);
}

std::optional<bool> optionalBoolean(const QJsonObject &o, QLatin1StringView key, bool fallback)
{
    return orDefault<bool>(o, key, fallback, boolean);
}

std::optional<QStringList> optionalStringList(const QJsonObject &o, QLatin1StringView key)
{
    if (!o.contains(key))
        return QStringList();
    return stringList(o.value(key));
}

// A sub-object that may be missing (an empty object then: its fields get their defaults).
std::optional<QJsonObject> optionalObject(const QJsonObject &o, QLatin1StringView key)
{
    if (!o.contains(key))
        return QJsonObject();
    const QJsonValue value = o.value(key);
    if (!value.isObject())
        return std::nullopt;
    return value.toObject();
}

// An id that may be missing (a new one then).
std::optional<QUuid> optionalUuid(const QJsonObject &o, QLatin1StringView key)
{
    if (!o.contains(key))
        return QUuid::createUuid();
    return uuid(o, key);
}

QString uuidText(const QUuid &id)
{
    return id.toString(QUuid::WithoutBraces);
}

} // namespace

QJsonObject toJson(const Target &target)
{
    QJsonObject o;
    o[QLatin1StringView("kind")] = nameOf(kTargetKinds, target.kind());
    switch (target.kind()) {
    case TargetKind::Folder:
        o[QLatin1StringView("path")] = target.as<FolderTarget>()->path;
        break;
    case TargetKind::Search:
        o[QLatin1StringView("rootPath")] = target.as<SearchTarget>()->rootPath;
        o[QLatin1StringView("query")] = target.as<SearchTarget>()->query;
        break;
    case TargetKind::Collection:
        o[QLatin1StringView("id")] = uuidText(target.as<CollectionTarget>()->id);
        break;
    case TargetKind::File:
        o[QLatin1StringView("path")] = target.as<FileTarget>()->path;
        break;
    case TargetKind::Application:
        o[QLatin1StringView("path")] = target.as<ApplicationTarget>()->path;
        o[QLatin1StringView("arguments")] = toArray(target.as<ApplicationTarget>()->arguments);
        break;
    case TargetKind::Url:
        o[QLatin1StringView("url")] =
            target.as<UrlTarget>()->url.toString(QUrl::FullyEncoded);
        break;
    }
    return o;
}

std::optional<Target> targetFromJson(const QJsonObject &o)
{
    const auto kind = valueOf(kTargetKinds, o.value(QLatin1StringView("kind")));
    if (!kind)
        return std::nullopt;

    switch (*kind) {
    case TargetKind::Folder: {
        const auto path = string(o, QLatin1StringView("path"));
        if (!path)
            return std::nullopt;
        return Target(FolderTarget{*path});
    }
    case TargetKind::Search: {
        const auto root = string(o, QLatin1StringView("rootPath"));
        const auto query = string(o, QLatin1StringView("query"));
        if (!root || !query)
            return std::nullopt;
        return Target(SearchTarget{*root, *query});
    }
    case TargetKind::Collection: {
        const auto id = uuid(o, QLatin1StringView("id"));
        if (!id)
            return std::nullopt;
        return Target(CollectionTarget{*id});
    }
    case TargetKind::File: {
        const auto path = string(o, QLatin1StringView("path"));
        if (!path)
            return std::nullopt;
        return Target(FileTarget{*path});
    }
    case TargetKind::Application: {
        const auto path = string(o, QLatin1StringView("path"));
        const auto arguments = stringList(o.value(QLatin1StringView("arguments")));
        if (!path || !arguments)
            return std::nullopt;
        return Target(ApplicationTarget{*path, *arguments});
    }
    case TargetKind::Url: {
        const auto text = string(o, QLatin1StringView("url"));
        if (!text)
            return std::nullopt;
        const QUrl url(*text, QUrl::StrictMode);
        if (!url.isValid())
            return std::nullopt;
        return Target(UrlTarget{url});
    }
    }
    return std::nullopt;
}

QJsonObject toJson(const ViewState &view)
{
    QJsonArray columns;
    for (const ColumnState &column : view.columns) {
        columns.append(QJsonObject{
            {QLatin1StringView("id"), column.id},
            {QLatin1StringView("width"), column.width},
            {QLatin1StringView("visible"), column.visible},
        });
    }

    return QJsonObject{
        {QLatin1StringView("mode"), nameOf(kViewModes, view.mode)},
        {QLatin1StringView("sort"),
         QJsonObject{
             {QLatin1StringView("column"), view.sort.column},
             {QLatin1StringView("direction"), nameOf(kSortDirections, view.sort.direction)},
         }},
        {QLatin1StringView("columns"), columns},
        {QLatin1StringView("scrollOffset"), view.scrollOffset},
        {QLatin1StringView("selectedNames"), toArray(view.selectedNames)},
        {QLatin1StringView("focusedName"), view.focusedName},
    };
}

std::optional<ViewState> viewStateFromJson(const QJsonObject &o)
{
    // Every field may be missing (its default then); a field of the wrong type is an error.
    const ViewState defaults;
    ViewState view;

    std::optional<ViewMode> mode = defaults.mode;
    if (o.contains(QLatin1StringView("mode")))
        mode = valueOf(kViewModes, o.value(QLatin1StringView("mode")));
    const auto sort = optionalObject(o, QLatin1StringView("sort"));
    std::optional<QString> sortColumn;
    std::optional<SortDirection> sortDirection = defaults.sort.direction;
    if (sort) {
        sortColumn = optionalString(*sort, QLatin1StringView("column"), defaults.sort.column);
        if (sort->contains(QLatin1StringView("direction")))
            sortDirection =
                valueOf(kSortDirections, sort->value(QLatin1StringView("direction")));
    }
    const auto scrollOffset = optionalInteger(o, QLatin1StringView("scrollOffset"), 0);
    const auto selected = optionalStringList(o, QLatin1StringView("selectedNames"));
    const auto focused = optionalString(o, QLatin1StringView("focusedName"));
    const QJsonValue columns = o.value(QLatin1StringView("columns"));

    if (!mode || !sort || !sortColumn || !sortDirection || !scrollOffset || !selected
        || !focused || !(columns.isUndefined() || columns.isArray())) {
        return std::nullopt;
    }

    for (const QJsonValue &item : columns.toArray()) {
        const QJsonObject c = item.toObject();
        const auto id = string(c, QLatin1StringView("id"));
        const auto width = optionalInteger(c, QLatin1StringView("width"), 0);
        const auto visible = optionalBoolean(c, QLatin1StringView("visible"), true);
        if (!id || !width || !visible)
            return std::nullopt;
        view.columns.append(ColumnState{*id, *width, *visible});
    }

    view.mode = *mode;
    view.sort = SortState{*sortColumn, *sortDirection};
    view.scrollOffset = *scrollOffset;
    view.selectedNames = *selected;
    view.focusedName = *focused;
    return view;
}

QJsonObject toJson(const Tab &tab)
{
    // Availability and history are memory only.
    return QJsonObject{
        {QLatin1StringView("id"), uuidText(tab.id())},
        {QLatin1StringView("target"), toJson(tab.target())},
        {QLatin1StringView("view"), toJson(tab.view())},
    };
}

std::optional<Tab> tabFromJson(const QJsonObject &o)
{
    // The target is required; a missing id or view gets a new id or the default view.
    const auto id = optionalUuid(o, QLatin1StringView("id"));
    const auto target = targetFromJson(o.value(QLatin1StringView("target")).toObject());
    const auto viewObject = optionalObject(o, QLatin1StringView("view"));
    const auto view = viewObject ? viewStateFromJson(*viewObject) : std::nullopt;
    if (!id || !target || !view)
        return std::nullopt;
    return Tab(*target, *view, *id);
}

QJsonObject toJson(const TabSet &tabSet)
{
    QJsonArray tabs;
    for (const Tab &tab : tabSet.tabs)
        tabs.append(toJson(tab));
    return QJsonObject{
        {QLatin1StringView("id"), uuidText(tabSet.id)},
        {QLatin1StringView("name"), tabSet.name},
        {QLatin1StringView("tabs"), tabs},
        {QLatin1StringView("activeTabIndex"), tabSet.activeTabIndex},
    };
}

std::optional<TabSet> tabSetFromJson(const QJsonObject &o)
{
    // The tabs are required; the rest gets defaults when missing.
    const auto id = optionalUuid(o, QLatin1StringView("id"));
    const auto name = optionalString(o, QLatin1StringView("name"));
    const auto active = optionalInteger(o, QLatin1StringView("activeTabIndex"), 0);
    const QJsonValue tabs = o.value(QLatin1StringView("tabs"));
    if (!id || !name || !active || !tabs.isArray())
        return std::nullopt;

    TabSet result;
    result.id = *id;
    result.name = *name;
    result.activeTabIndex = *active;
    for (const QJsonValue &item : tabs.toArray()) {
        auto tab = tabFromJson(item.toObject());
        if (!tab)
            return std::nullopt;
        result.tabs.push_back(std::move(*tab));
    }
    return result;
}

QJsonObject toJson(const PaneState &pane)
{
    QJsonArray sets;
    for (const TabSet &set : pane.tabSets)
        sets.append(toJson(set));
    QJsonArray closed;
    for (const ClosedTab &tab : pane.closedTabs) {
        closed.append(QJsonObject{
            {QLatin1StringView("index"), tab.index},
            {QLatin1StringView("tab"), toJson(tab.tab)},
        });
    }
    return QJsonObject{
        {QLatin1StringView("tabSets"), sets},
        {QLatin1StringView("activeTabSetIndex"), pane.activeTabSetIndex},
        {QLatin1StringView("tree"),
         QJsonObject{
             {QLatin1StringView("visible"), pane.tree.visible},
             {QLatin1StringView("width"), pane.tree.width},
             {QLatin1StringView("expandedPaths"), toArray(pane.tree.expandedPaths)},
             {QLatin1StringView("selectedPath"), pane.tree.selectedPath},
         }},
        {QLatin1StringView("closedTabs"), closed},
    };
}

std::optional<PaneState> paneStateFromJson(const QJsonObject &o)
{
    // The tab sets are required; the tree and the closed tabs get defaults when missing.
    const TreeState defaultTree;
    const auto active = optionalInteger(o, QLatin1StringView("activeTabSetIndex"), 0);
    const QJsonValue sets = o.value(QLatin1StringView("tabSets"));
    const auto tree = optionalObject(o, QLatin1StringView("tree"));
    if (!active || !sets.isArray() || !tree)
        return std::nullopt;
    const auto treeVisible =
        optionalBoolean(*tree, QLatin1StringView("visible"), defaultTree.visible);
    const auto treeWidth = optionalInteger(*tree, QLatin1StringView("width"), defaultTree.width);
    const auto expanded = optionalStringList(*tree, QLatin1StringView("expandedPaths"));
    const auto treeSelected = optionalString(*tree, QLatin1StringView("selectedPath"));
    const QJsonValue closed = o.value(QLatin1StringView("closedTabs"));
    if (!treeVisible || !treeWidth || !expanded || !treeSelected
        || !(closed.isUndefined() || closed.isArray()))
        return std::nullopt;

    PaneState result;
    result.activeTabSetIndex = *active;
    result.tree = TreeState{*treeVisible, *treeWidth, *expanded, *treeSelected};
    for (const QJsonValue &item : sets.toArray()) {
        auto set = tabSetFromJson(item.toObject());
        if (!set)
            return std::nullopt;
        result.tabSets.push_back(std::move(*set));
    }
    for (const QJsonValue &item : closed.toArray()) {
        const QJsonObject entry = item.toObject();
        const auto index = optionalInteger(entry, QLatin1StringView("index"), 0);
        auto tab = tabFromJson(entry.value(QLatin1StringView("tab")).toObject());
        if (!index || !tab)
            return std::nullopt;
        result.closedTabs.push_back(ClosedTab{std::move(*tab), *index});
    }
    return result;
}

QJsonObject toJson(const Workspace &workspace)
{
    return QJsonObject{
        {QLatin1StringView("id"), uuidText(workspace.id)},
        {QLatin1StringView("name"), workspace.name},
        {QLatin1StringView("left"), toJson(workspace.left)},
        {QLatin1StringView("right"), toJson(workspace.right)},
    };
}

std::optional<Workspace> workspaceFromJson(const QJsonObject &o)
{
    // Both panes are required; the id and the name get defaults when missing.
    const auto id = optionalUuid(o, QLatin1StringView("id"));
    const auto name = optionalString(o, QLatin1StringView("name"));
    auto left = paneStateFromJson(o.value(QLatin1StringView("left")).toObject());
    auto right = paneStateFromJson(o.value(QLatin1StringView("right")).toObject());
    if (!id || !name || !left || !right)
        return std::nullopt;

    Workspace result;
    result.id = *id;
    result.name = *name;
    result.left = std::move(*left);
    result.right = std::move(*right);
    return result;
}

} // namespace duo::core::json
