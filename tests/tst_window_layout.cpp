#include <QSignalSpy>
#include <QTest>

#include "duo/core/layout/window_layout_state.h"
#include "duo/core/model/view_state.h"

using namespace duo::core;

namespace {

TabSet makeSet(const QString &name, std::initializer_list<QString> paths, int activeTab = 0)
{
    TabSet set;
    set.name = name;
    for (const QString &path : paths)
        set.tabs.emplace_back(FolderTarget{path});
    set.activeTabIndex = activeTab;
    return set;
}

// Left: two tab sets, the second active, with a non-default view state.
// Right: one tab set with one tab.
Workspace makeWorkspace()
{
    Workspace workspace;
    workspace.name = QStringLiteral("test");

    workspace.left.tabSets.push_back(makeSet(QStringLiteral("L1"), {QStringLiteral("/l/a")}));
    workspace.left.tabSets.push_back(
        makeSet(QStringLiteral("L2"), {QStringLiteral("/l/b"), QStringLiteral("/l/c")}, 1));
    workspace.left.activeTabSetIndex = 1;
    ViewState view;
    view.mode = ViewMode::Icons;
    view.scrollOffset = 42;
    view.focusedName = QStringLiteral("x.txt");
    workspace.left.tabSets[1].tabs[1].setView(view);

    workspace.right.tabSets.push_back(makeSet(QStringLiteral("R1"), {QStringLiteral("/r/a")}));
    return workspace;
}

QList<QUuid> setIds(const PaneState &pane)
{
    QList<QUuid> ids;
    for (const TabSet &set : pane.tabSets)
        ids.append(set.id);
    return ids;
}

} // namespace

class TestWindowLayout : public QObject
{
    Q_OBJECT

private slots:
    void defaults()
    {
        const WindowLayoutState state(makeWorkspace());
        QCOMPARE(state.layout(), PaneLayout::SideBySide);
        QCOMPARE(state.onePane(), false);
        QCOMPARE(state.shownMode(), PaneLayoutMode::SideBySide);
        QCOMPARE(state.activePane(), PaneSide::Left);
        QCOMPARE(state.theme(), ThemeChoice::System);
        QCOMPARE(state.workspace().name, QStringLiteral("test"));
    }

    void toggleLayoutSwitchesSideBySideAndStacked()
    {
        WindowLayoutState state(makeWorkspace());
        QSignalSpy spy(&state, &WindowLayoutState::changed);
        state.toggleLayout();
        QCOMPARE(state.layout(), PaneLayout::Stacked);
        QCOMPARE(state.shownMode(), PaneLayoutMode::Stacked);
        QCOMPARE(spy.count(), 1);
        state.toggleLayout();
        QCOMPARE(state.layout(), PaneLayout::SideBySide);
        QCOMPARE(state.shownMode(), PaneLayoutMode::SideBySide);
        QCOMPARE(spy.count(), 2);
        QCOMPARE(state.onePane(), false);
    }

    void onePaneOffReturnsTheChosenLayout()
    {
        WindowLayoutState state(makeWorkspace());
        state.setOnePane(true);
        QCOMPARE(state.shownMode(), PaneLayoutMode::One);
        QCOMPARE(state.layout(), PaneLayout::SideBySide);
        state.setOnePane(false);
        QCOMPARE(state.shownMode(), PaneLayoutMode::SideBySide);

        state.toggleLayout(); // stacked
        state.toggleOnePane();
        QCOMPARE(state.onePane(), true);
        QCOMPARE(state.shownMode(), PaneLayoutMode::One);
        state.toggleOnePane();
        QCOMPARE(state.onePane(), false);
        QCOMPARE(state.shownMode(), PaneLayoutMode::Stacked);
    }

    void layoutChangeWhileOnePaneIsOnIsRemembered()
    {
        WindowLayoutState state(makeWorkspace());
        state.setOnePane(true);
        QSignalSpy spy(&state, &WindowLayoutState::changed);
        state.toggleLayout();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(state.shownMode(), PaneLayoutMode::One); // still one pane
        QCOMPARE(state.layout(), PaneLayout::Stacked);
        state.setOnePane(false);
        QCOMPARE(state.shownMode(), PaneLayoutMode::Stacked);
    }

    // Layout button, table row 1: side by side, one pane off.
    void layoutButtonFromSideBySide()
    {
        WindowLayoutState state(makeWorkspace());
        QCOMPARE(state.layoutButtonTarget(), PaneLayout::Stacked);
        QSignalSpy spy(&state, &WindowLayoutState::changed);
        state.pressLayoutButton();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(state.onePane(), false);
        QCOMPARE(state.shownMode(), PaneLayoutMode::Stacked);
        QCOMPARE(state.layoutButtonTarget(), PaneLayout::SideBySide);
    }

    // Layout button, table row 2: stacked, one pane off.
    void layoutButtonFromStacked()
    {
        WindowLayoutState state(makeWorkspace());
        state.toggleLayout(); // stacked
        QCOMPARE(state.layoutButtonTarget(), PaneLayout::SideBySide);
        QSignalSpy spy(&state, &WindowLayoutState::changed);
        state.pressLayoutButton();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(state.onePane(), false);
        QCOMPARE(state.shownMode(), PaneLayoutMode::SideBySide);
        QCOMPARE(state.layoutButtonTarget(), PaneLayout::Stacked);
    }

    // Layout button, table row 3: one pane on, remembered side by side.
    void layoutButtonLeavesOnePaneToSideBySide()
    {
        WindowLayoutState state(makeWorkspace());
        state.setOnePane(true);
        QCOMPARE(state.layoutButtonTarget(), PaneLayout::SideBySide);
        QSignalSpy spy(&state, &WindowLayoutState::changed);
        state.pressLayoutButton();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(state.onePane(), false);
        QCOMPARE(state.shownMode(), PaneLayoutMode::SideBySide);
        QCOMPARE(state.layoutButtonTarget(), PaneLayout::Stacked);
    }

    // Layout button, table row 4: one pane on, remembered stacked.
    void layoutButtonLeavesOnePaneToStacked()
    {
        WindowLayoutState state(makeWorkspace());
        state.toggleLayout(); // stacked
        state.setOnePane(true);
        QCOMPARE(state.layoutButtonTarget(), PaneLayout::Stacked);
        QSignalSpy spy(&state, &WindowLayoutState::changed);
        state.pressLayoutButton();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(state.onePane(), false);
        QCOMPARE(state.shownMode(), PaneLayoutMode::Stacked);
        QCOMPARE(state.layoutButtonTarget(), PaneLayout::SideBySide);
    }

    // The "One pane" toggle is unchanged: off -> on -> off returns the remembered layout,
    // also after the layout was changed by the layout button.
    void onePaneToggleAfterLayoutButtonReturnsRememberedLayout()
    {
        WindowLayoutState state(makeWorkspace());
        state.pressLayoutButton(); // stacked
        state.toggleOnePane();
        QCOMPARE(state.shownMode(), PaneLayoutMode::One);
        state.toggleOnePane();
        QCOMPARE(state.shownMode(), PaneLayoutMode::Stacked);
    }

    void onePaneNotifiesOnceAndNotOnNoOp()
    {
        WindowLayoutState state(makeWorkspace());
        QSignalSpy spy(&state, &WindowLayoutState::changed);
        state.setOnePane(false); // already off
        QCOMPARE(spy.count(), 0);
        state.setOnePane(true);
        QCOMPARE(spy.count(), 1);
        state.setOnePane(true);
        QCOMPARE(spy.count(), 1);
        state.toggleOnePane();
        QCOMPARE(spy.count(), 2);
    }

    // Layout and "One pane" do not touch the panes or the active pane, and the other
    // operations do not touch layout or "One pane".
    void layoutAndOnePaneAreIndependentOfSwapAndActivePane()
    {
        WindowLayoutState state(makeWorkspace());
        state.setActivePane(PaneSide::Right);
        const QList<QUuid> leftIds = setIds(state.pane(PaneSide::Left));
        const QList<QUuid> rightIds = setIds(state.pane(PaneSide::Right));
        state.toggleLayout();
        state.setOnePane(true);
        state.toggleLayout();
        state.setOnePane(false);
        QCOMPARE(state.activePane(), PaneSide::Right);
        QCOMPARE(setIds(state.pane(PaneSide::Left)), leftIds);
        QCOMPARE(setIds(state.pane(PaneSide::Right)), rightIds);

        state.toggleLayout(); // stacked
        state.setOnePane(true);
        state.swapPanes();
        state.setActivePane(PaneSide::Left);
        state.setTheme(ThemeChoice::Dark);
        QCOMPARE(state.layout(), PaneLayout::Stacked);
        QCOMPARE(state.onePane(), true);
        QCOMPARE(state.shownMode(), PaneLayoutMode::One);
    }

    void swapExchangesContentAndKeepsActivePosition()
    {
        WindowLayoutState state(makeWorkspace());
        state.setActivePane(PaneSide::Right);
        const QList<QUuid> leftIds = setIds(state.pane(PaneSide::Left));
        const QList<QUuid> rightIds = setIds(state.pane(PaneSide::Right));
        const ViewState leftView = state.pane(PaneSide::Left).tabSets[1].tabs[1].view();

        QSignalSpy spy(&state, &WindowLayoutState::changed);
        state.swapPanes();
        QCOMPARE(spy.count(), 1);

        QCOMPARE(setIds(state.pane(PaneSide::Left)), rightIds);
        QCOMPARE(setIds(state.pane(PaneSide::Right)), leftIds);
        QCOMPARE(state.pane(PaneSide::Right).activeTabSetIndex, 1);
        QCOMPARE(state.pane(PaneSide::Right).tabSets[1].activeTabIndex, 1);
        QCOMPARE(state.pane(PaneSide::Right).tabSets[1].tabs[1].view(), leftView);
        QCOMPARE(activeFolderPath(state.pane(PaneSide::Left)), QStringLiteral("/r/a"));
        QCOMPARE(activeFolderPath(state.pane(PaneSide::Right)), QStringLiteral("/l/c"));
        QCOMPARE(state.activePane(), PaneSide::Right);
    }

    void swapTwiceRestores()
    {
        WindowLayoutState state(makeWorkspace());
        const QList<QUuid> leftIds = setIds(state.pane(PaneSide::Left));
        const QList<QUuid> rightIds = setIds(state.pane(PaneSide::Right));
        state.swapPanes();
        state.swapPanes();
        QCOMPARE(setIds(state.pane(PaneSide::Left)), leftIds);
        QCOMPARE(setIds(state.pane(PaneSide::Right)), rightIds);
        QCOMPARE(activeFolderPath(state.pane(PaneSide::Left)), QStringLiteral("/l/c"));
        QCOMPARE(state.activePane(), PaneSide::Left);
    }

    void setActivePaneNotifiesOnceAndNotOnNoOp()
    {
        WindowLayoutState state(makeWorkspace());
        QSignalSpy spy(&state, &WindowLayoutState::changed);
        state.setActivePane(PaneSide::Left); // already left
        QCOMPARE(spy.count(), 0);
        state.setActivePane(PaneSide::Right);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(state.activePane(), PaneSide::Right);
        state.setActivePane(PaneSide::Right);
        QCOMPARE(spy.count(), 1);
    }

    void setThemeNotifiesOnceAndNotOnNoOp()
    {
        WindowLayoutState state(makeWorkspace());
        QSignalSpy spy(&state, &WindowLayoutState::changed);
        state.setTheme(ThemeChoice::System); // already system
        QCOMPARE(spy.count(), 0);
        state.setTheme(ThemeChoice::Dark);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(state.theme(), ThemeChoice::Dark);
        state.setTheme(ThemeChoice::Dark);
        QCOMPARE(spy.count(), 1);
        state.setTheme(ThemeChoice::Light);
        QCOMPARE(spy.count(), 2);
        QCOMPARE(state.theme(), ThemeChoice::Light);
    }

    void activeFolderPathOfEmptyPaneIsEmpty()
    {
        QVERIFY(activeFolderPath(PaneState{}).isEmpty());
        PaneState pane;
        pane.tabSets.push_back(TabSet{});
        QVERIFY(activeFolderPath(pane).isEmpty());
        pane.tabSets[0].tabs.emplace_back(SearchTarget{QStringLiteral("/"), QStringLiteral("q")});
        QVERIFY(activeFolderPath(pane).isEmpty());
    }

    // Inventory: "Table and icons (tiles): two modes of the list. Switching modes in one click."
    void viewModeDefaultIsTable()
    {
        QCOMPARE(ViewState{}.mode, ViewMode::Table);
        QCOMPARE(Tab(FolderTarget{QStringLiteral("/x")}).view().mode, ViewMode::Table);
        const WindowLayoutState state(makeWorkspace());
        QCOMPARE(state.activeTabViewMode(PaneSide::Right), ViewMode::Table);
        // A pane without a tab shows no list; its mode reads as the default.
        Workspace empty;
        const WindowLayoutState emptyState(empty);
        QCOMPARE(emptyState.activeTabViewMode(PaneSide::Left), ViewMode::Table);
    }

    void viewModeSwitchNotifiesOnceAndNotOnNoOp()
    {
        WindowLayoutState state(makeWorkspace());
        QSignalSpy viewSpy(&state, &WindowLayoutState::tabViewChanged);
        QSignalSpy layoutSpy(&state, &WindowLayoutState::changed);

        state.setActiveTabViewMode(PaneSide::Right, ViewMode::Icons);
        QCOMPARE(state.activeTabViewMode(PaneSide::Right), ViewMode::Icons);
        QCOMPARE(viewSpy.count(), 1);
        QCOMPARE(viewSpy.at(0).at(0).value<PaneSide>(), PaneSide::Right);

        state.setActiveTabViewMode(PaneSide::Right, ViewMode::Icons); // no-op
        QCOMPARE(viewSpy.count(), 1);

        state.toggleActiveTabViewMode(PaneSide::Right);
        QCOMPARE(state.activeTabViewMode(PaneSide::Right), ViewMode::Table);
        QCOMPARE(viewSpy.count(), 2);
        state.toggleActiveTabViewMode(PaneSide::Right);
        QCOMPARE(state.activeTabViewMode(PaneSide::Right), ViewMode::Icons);
        QCOMPARE(viewSpy.count(), 3);

        // The window layout is not affected.
        QCOMPARE(layoutSpy.count(), 0);

        // A pane without an active tab: nothing changes, nothing is emitted.
        Workspace empty;
        WindowLayoutState emptyState(empty);
        QSignalSpy emptySpy(&emptyState, &WindowLayoutState::tabViewChanged);
        emptyState.toggleActiveTabViewMode(PaneSide::Left);
        emptyState.setActiveTabViewMode(PaneSide::Left, ViewMode::Icons);
        QCOMPARE(emptySpy.count(), 0);
    }

    void viewModeIsPerTab()
    {
        WindowLayoutState state(makeWorkspace());
        // Two tabs of the same tab set: the active one (index 1) shows icons, the other a table.
        const TabSet &set = state.pane(PaneSide::Left).tabSets[1];
        QCOMPARE(set.tabs[1].view().mode, ViewMode::Icons);
        QCOMPARE(set.tabs[0].view().mode, ViewMode::Table);
        QCOMPARE(state.activeTabViewMode(PaneSide::Left), ViewMode::Icons);

        // Switching the left pane changes only its active tab; the right pane keeps its mode.
        state.toggleActiveTabViewMode(PaneSide::Left);
        QCOMPARE(state.activeTabViewMode(PaneSide::Left), ViewMode::Table);
        QCOMPARE(state.pane(PaneSide::Left).tabSets[1].tabs[0].view().mode, ViewMode::Table);
        QCOMPARE(state.pane(PaneSide::Left).tabSets[0].tabs[0].view().mode, ViewMode::Table);
        QCOMPARE(state.activeTabViewMode(PaneSide::Right), ViewMode::Table);

        state.toggleActiveTabViewMode(PaneSide::Right);
        QCOMPARE(state.activeTabViewMode(PaneSide::Right), ViewMode::Icons);
        QCOMPARE(state.activeTabViewMode(PaneSide::Left), ViewMode::Table);

        // The other view state of the tab is kept.
        const ViewState &view = state.activeTab(PaneSide::Left)->view();
        QCOMPARE(view.scrollOffset, 42);
        QCOMPARE(view.focusedName, QStringLiteral("x.txt"));
    }

    void swapKeepsViewModes()
    {
        WindowLayoutState state(makeWorkspace());
        QCOMPARE(state.activeTabViewMode(PaneSide::Left), ViewMode::Icons);
        QCOMPARE(state.activeTabViewMode(PaneSide::Right), ViewMode::Table);
        state.swapPanes();
        QCOMPARE(state.activeTabViewMode(PaneSide::Left), ViewMode::Table);
        QCOMPARE(state.activeTabViewMode(PaneSide::Right), ViewMode::Icons);
        // The modes moved with the tabs: the other tab of that tab set still shows a table.
        QCOMPARE(state.pane(PaneSide::Right).tabSets[1].tabs[0].view().mode, ViewMode::Table);
        state.swapPanes();
        QCOMPARE(state.activeTabViewMode(PaneSide::Left), ViewMode::Icons);
        QCOMPARE(state.activeTabViewMode(PaneSide::Right), ViewMode::Table);
    }
};

QTEST_APPLESS_MAIN(TestWindowLayout)

#include "tst_window_layout.moc"
