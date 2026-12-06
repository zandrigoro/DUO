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
        QCOMPARE(state.mode(), PaneLayoutMode::SideBySide);
        QCOMPARE(state.activePane(), PaneSide::Left);
        QCOMPARE(state.theme(), ThemeChoice::System);
        QCOMPARE(state.workspace().name, QStringLiteral("test"));
    }

    void cycleOrderIsSideBySideStackedOne()
    {
        QCOMPARE(nextPaneLayoutMode(PaneLayoutMode::SideBySide), PaneLayoutMode::Stacked);
        QCOMPARE(nextPaneLayoutMode(PaneLayoutMode::Stacked), PaneLayoutMode::One);
        QCOMPARE(nextPaneLayoutMode(PaneLayoutMode::One), PaneLayoutMode::SideBySide);

        WindowLayoutState state(makeWorkspace());
        QSignalSpy spy(&state, &WindowLayoutState::changed);
        state.cycleMode();
        QCOMPARE(state.mode(), PaneLayoutMode::Stacked);
        state.cycleMode();
        QCOMPARE(state.mode(), PaneLayoutMode::One);
        state.cycleMode();
        QCOMPARE(state.mode(), PaneLayoutMode::SideBySide);
        QCOMPARE(spy.count(), 3);
    }

    // The mode is only what the user chose: no other operation changes it.
    void modeNeverChangesOnItsOwn()
    {
        WindowLayoutState state(makeWorkspace());
        state.cycleMode(); // stacked
        state.swapPanes();
        state.setActivePane(PaneSide::Right);
        state.setTheme(ThemeChoice::Dark);
        state.setActivePane(PaneSide::Left);
        state.swapPanes();
        QCOMPARE(state.mode(), PaneLayoutMode::Stacked);
        state.cycleMode(); // one
        state.setActivePane(PaneSide::Right);
        state.swapPanes();
        QCOMPARE(state.mode(), PaneLayoutMode::One);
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
};

QTEST_APPLESS_MAIN(TestWindowLayout)

#include "tst_window_layout.moc"
