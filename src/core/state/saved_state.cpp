#include "duo/core/state/saved_state.h"

#include "duo/core/model/model_json.h"
#include "duo/core/window_metrics.h"

#include <QJsonArray>
#include <QJsonValue>

#include <algorithm>
#include <array>
#include <cstddef>
#include <initializer_list>
#include <utility>

namespace duo::core {

namespace {

template <typename E, std::size_t N>
using Names = std::array<std::pair<E, QLatin1StringView>, N>;

constexpr Names<PaneLayout, 2> kLayouts{{
    {PaneLayout::SideBySide, QLatin1StringView("sideBySide")},
    {PaneLayout::Stacked, QLatin1StringView("stacked")},
}};

constexpr Names<PaneSide, 2> kSides{{
    {PaneSide::Left, QLatin1StringView("left")},
    {PaneSide::Right, QLatin1StringView("right")},
}};

constexpr Names<ThemeChoice, 3> kThemes{{
    {ThemeChoice::System, QLatin1StringView("system")},
    {ThemeChoice::Light, QLatin1StringView("light")},
    {ThemeChoice::Dark, QLatin1StringView("dark")},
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

// The value named in `object[key]`, or `fallback` when it is missing or unknown.
template <typename E, std::size_t N>
E valueOr(const Names<E, N> &names, const QJsonObject &object, QLatin1StringView key, E fallback)
{
    const QString text = object.value(key).toString();
    for (const auto &[e, name] : names) {
        if (text == name)
            return e;
    }
    return fallback;
}

bool boolOr(const QJsonObject &object, QLatin1StringView key, bool fallback)
{
    const QJsonValue value = object.value(key);
    return value.isBool() ? value.toBool() : fallback;
}

std::optional<WindowGeometry> geometryFromJson(const QJsonValue &value)
{
    if (!value.isObject())
        return std::nullopt;
    const QJsonObject o = value.toObject();
    for (const char *key : {"x", "y", "width", "height"}) {
        if (!o.value(QLatin1StringView(key)).isDouble())
            return std::nullopt;
    }
    WindowGeometry geometry;
    geometry.normal = QRect(o.value(QLatin1StringView("x")).toInt(),
                            o.value(QLatin1StringView("y")).toInt(),
                            o.value(QLatin1StringView("width")).toInt(),
                            o.value(QLatin1StringView("height")).toInt());
    if (geometry.normal.width() <= 0 || geometry.normal.height() <= 0)
        return std::nullopt;
    geometry.maximized = boolOr(o, QLatin1StringView("maximized"), false);
    geometry.screen = o.value(QLatin1StringView("screen")).toString();
    return geometry;
}

void normalizePane(PaneState &pane, const PaneState &fallback)
{
    std::erase_if(pane.tabSets, [](const TabSet &set) { return set.tabs.empty(); });
    if (pane.tabSets.empty()) {
        pane.tabSets = fallback.tabSets;
        pane.activeTabSetIndex = fallback.activeTabSetIndex;
    }
    const int setCount = static_cast<int>(pane.tabSets.size());
    pane.activeTabSetIndex = std::clamp(pane.activeTabSetIndex, 0, setCount - 1);
    for (TabSet &set : pane.tabSets) {
        const int tabCount = static_cast<int>(set.tabs.size());
        set.activeTabIndex = std::clamp(set.activeTabIndex, 0, tabCount - 1);
    }
    const auto limit = static_cast<std::size_t>(WindowLayoutState::kClosedTabLimit);
    if (pane.closedTabs.size() > limit)
        pane.closedTabs.erase(pane.closedTabs.begin(),
                              pane.closedTabs.end() - static_cast<std::ptrdiff_t>(limit));
    for (ClosedTab &closed : pane.closedTabs)
        closed.index = std::max(0, closed.index);
    pane.tree.width = std::max(0, pane.tree.width);
}

// The size `wanted` made to fit `area`, but never below the minimum window size.
QSize boundedSize(QSize wanted, const QRect &area)
{
    const QSize minimum = minimumWindowSize();
    wanted = wanted.boundedTo(area.size());
    return wanted.expandedTo(minimum);
}

bool fitsOn(const QRect &frame, const QRect &area)
{
    if (!area.contains(QPoint(frame.center().x(), frame.top())))
        return false;
    const QRect shown = frame.intersected(area);
    const qint64 shownArea = qint64(shown.width()) * shown.height();
    const qint64 frameArea = qint64(frame.width()) * frame.height();
    return shownArea * 2 >= frameArea;
}

} // namespace

namespace json {

QJsonObject toJson(const SavedState &state)
{
    QJsonObject windowSizes;
    for (auto it = state.layout.windowSizes.cbegin(); it != state.layout.windowSizes.cend(); ++it)
        windowSizes[it.key()] = QJsonArray{it.value().width(), it.value().height()};
    QJsonObject workspace = json::toJson(state.workspace);
    if (!state.saveHistory) {
        // The closed tabs are part of the history: not kept between runs.
        for (const QLatin1StringView side : {QLatin1StringView("left"), QLatin1StringView("right")}) {
            QJsonObject pane = workspace.value(side).toObject();
            pane[QLatin1StringView("closedTabs")] = QJsonArray();
            workspace[side] = pane;
        }
    }
    QJsonObject o{
        {QLatin1StringView("version"), kStateVersion},
        {QLatin1StringView("workspace"), workspace},
        {QLatin1StringView("layout"),
         QJsonObject{
             {QLatin1StringView("layout"), nameOf(kLayouts, state.layout.layout)},
             {QLatin1StringView("viewer"), state.layout.viewer},
             {QLatin1StringView("onePane"), state.layout.onePane},
             {QLatin1StringView("activePane"), nameOf(kSides, state.layout.activePane)},
             {QLatin1StringView("theme"), nameOf(kThemes, state.layout.theme)},
             {QLatin1StringView("windowSizes"), windowSizes},
         }},
        {QLatin1StringView("settings"),
         QJsonObject{
             {QLatin1StringView("showHidden"), state.showHidden},
             {QLatin1StringView("saveHistory"), state.saveHistory},
             {QLatin1StringView("askDeleteWithoutTrash"), state.askDeleteWithoutTrash},
             {QLatin1StringView("askDeleteForGood"), state.askDeleteForGood},
         }},
    };
    if (state.window) {
        const QRect &r = state.window->normal;
        o[QLatin1StringView("window")] = QJsonObject{
            {QLatin1StringView("x"), r.x()},
            {QLatin1StringView("y"), r.y()},
            {QLatin1StringView("width"), r.width()},
            {QLatin1StringView("height"), r.height()},
            {QLatin1StringView("maximized"), state.window->maximized},
            {QLatin1StringView("screen"), state.window->screen},
        };
    }
    return o;
}

SavedState savedStateFromJson(const QJsonObject &o, const SavedState &defaults,
                              StateReadResult *result)
{
    const auto report = [&](StateReadResult value) {
        if (result)
            *result = value;
    };
    const QJsonValue version = o.value(QLatin1StringView("version"));
    // A file without a version, or with a version below 1, is not ours.
    if (!version.isDouble() || version.toInt() < 1) {
        report(StateReadResult::Invalid);
        return defaults;
    }
    const bool newer = version.toInt() > kStateVersion;

    SavedState state = defaults;
    const QJsonValue workspace = o.value(QLatin1StringView("workspace"));
    if (!workspace.isUndefined()) {
        auto read = workspace.isObject() ? workspaceFromJson(workspace.toObject())
                                         : std::nullopt;
        if (!read && !newer) {
            report(StateReadResult::Invalid);
            return defaults;
        }
        if (read)
            state.workspace = normalizedWorkspace(std::move(*read), defaults.workspace);
    }

    const QJsonObject layout = o.value(QLatin1StringView("layout")).toObject();
    state.layout.layout =
        valueOr(kLayouts, layout, QLatin1StringView("layout"), defaults.layout.layout);
    state.layout.viewer = boolOr(layout, QLatin1StringView("viewer"), defaults.layout.viewer);
    state.layout.onePane =
        boolOr(layout, QLatin1StringView("onePane"), defaults.layout.onePane);
    state.layout.activePane =
        valueOr(kSides, layout, QLatin1StringView("activePane"), defaults.layout.activePane);
    state.layout.theme =
        valueOr(kThemes, layout, QLatin1StringView("theme"), defaults.layout.theme);
    const QJsonObject windowSizes = layout.value(QLatin1StringView("windowSizes")).toObject();
    for (auto it = windowSizes.constBegin(); it != windowSizes.constEnd(); ++it) {
        const QJsonArray pair = it.value().toArray();
        const QSize size(pair.at(0).toInt(), pair.at(1).toInt());
        if (!size.isEmpty())
            state.layout.windowSizes.insert(it.key(), size);
    }

    if (const auto window = geometryFromJson(o.value(QLatin1StringView("window"))))
        state.window = window;

    const QJsonObject settings = o.value(QLatin1StringView("settings")).toObject();
    state.showHidden =
        boolOr(settings, QLatin1StringView("showHidden"), defaults.showHidden);
    state.saveHistory =
        boolOr(settings, QLatin1StringView("saveHistory"), defaults.saveHistory);
    state.askDeleteWithoutTrash =
        boolOr(settings, QLatin1StringView("askDeleteWithoutTrash"), defaults.askDeleteWithoutTrash);
    state.askDeleteForGood =
        boolOr(settings, QLatin1StringView("askDeleteForGood"), defaults.askDeleteForGood);
    if (!state.saveHistory) {
        // Not kept while history is not saved (a file edited by hand).
        state.workspace.left.closedTabs.clear();
        state.workspace.right.closedTabs.clear();
    }

    report(newer ? StateReadResult::NewerVersion : StateReadResult::Ok);
    return state;
}

} // namespace json

Workspace normalizedWorkspace(Workspace workspace, const Workspace &defaults)
{
    normalizePane(workspace.left, defaults.left);
    normalizePane(workspace.right, defaults.right);
    return workspace;
}

WindowGeometry fitWindowGeometry(const std::optional<WindowGeometry> &saved,
                                 const QList<ScreenArea> &screens, int primary)
{
    WindowGeometry result;
    result.maximized = saved && saved->maximized;
    if (screens.isEmpty()) {
        result.normal = QRect(QPoint(), defaultWindowSize());
        return result;
    }

    // The saved screen first, then the others.
    QList<ScreenArea> order = screens;
    if (saved) {
        std::stable_partition(order.begin(), order.end(), [&](const ScreenArea &screen) {
            return screen.name == saved->screen;
        });
    }
    if (saved && saved->normal.isValid()) {
        for (const ScreenArea &screen : order) {
            const QRect frame(saved->normal.topLeft(),
                              boundedSize(saved->normal.size(), screen.available));
            if (fitsOn(frame, screen.available)) {
                result.normal = frame;
                result.screen = screen.name;
                return result;
            }
        }
    }

    const int primaryIndex = std::clamp(primary, 0, static_cast<int>(screens.size()) - 1);
    const ScreenArea *target = &screens[primaryIndex];
    if (saved) {
        for (const ScreenArea &screen : screens) {
            if (screen.name == saved->screen) {
                target = &screen;
                break;
            }
        }
    }
    const QSize size = boundedSize(defaultWindowSize(), target->available);
    QRect frame(QPoint(), size);
    frame.moveCenter(target->available.center());
    result.normal = frame;
    result.screen = target->name;
    return result;
}

} // namespace duo::core
