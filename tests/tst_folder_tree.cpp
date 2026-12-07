#include <QDir>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/tree/folder_tree_model.h"
#include "duo/core/tree/folder_tree_roots.h"
#include "duo/core/tree/pane_tree.h"
#include "test_support.h"

using namespace duo::core;
using duo::core::platform::KnownFolders;
using duo::core::platform::PlatformOs;
using duo::core::platform::VolumeInfo;

Q_DECLARE_METATYPE(duo::core::platform::PlatformOs)

namespace {

VolumeInfo volume(const QString &root, const QString &label = {})
{
    VolumeInfo info;
    info.rootPath = root;
    info.label = label;
    info.isReady = true;
    return info;
}

QStringList rootPaths(const QList<TreeRoot> &roots)
{
    QStringList paths;
    for (const TreeRoot &root : roots)
        paths << root.path;
    return paths;
}

bool makeFolder(const QString &path)
{
    return QDir().mkpath(path);
}

// A hidden folder: a leading dot on Linux and macOS, the hidden attribute on Windows.
QString makeHiddenFolder(const QString &parent, const QString &name)
{
    if (duo::tests::isWindows()) {
        const QString path = parent + QLatin1Char('/') + name;
        if (!makeFolder(path)
            || !duo::tests::runWindowsCommand(
                {QStringLiteral("attrib"), QStringLiteral("+h"), QDir::toNativeSeparators(path)}))
            return {};
        return name;
    }
    const QString dotted = QLatin1Char('.') + name;
    return makeFolder(parent + QLatin1Char('/') + dotted) ? dotted : QString();
}

QStringList childNames(const QAbstractItemModel &model, const QModelIndex &parent)
{
    QStringList names;
    for (int row = 0; row < model.rowCount(parent); ++row)
        names << model.index(row, 0, parent).data().toString();
    return names;
}

QList<TreeRoot> oneRoot(const QString &path)
{
    return {TreeRoot{TreeRootKind::Volume, QDir::cleanPath(path), QStringLiteral("T")}};
}

Workspace workspaceWith(const QStringList &leftTabs, const QString &rightFolder)
{
    Workspace workspace;
    TabSet left;
    for (const QString &path : leftTabs)
        left.tabs.emplace_back(FolderTarget{path});
    workspace.left.tabSets.push_back(std::move(left));
    TabSet right;
    right.tabs.emplace_back(FolderTarget{rightFolder});
    workspace.right.tabSets.push_back(std::move(right));
    return workspace;
}

} // namespace

class TestFolderTree : public QObject
{
    Q_OBJECT

private:
    const FolderSourceRegistry m_registry = FolderSourceRegistry::withBuiltInProviders();

    // A model with `root` as its only root, the root expanded and read.
    void expandRoot(FolderTreeModel &model, const QString &root)
    {
        model.setRoots(oneRoot(root));
        model.expand(model.index(0, 0));
        QTRY_VERIFY(model.isIdle());
    }

    QModelIndex child(const FolderTreeModel &model, const QModelIndex &parent, const QString &name)
    {
        for (int row = 0; row < model.rowCount(parent); ++row) {
            const QModelIndex index = model.index(row, 0, parent);
            if (index.data().toString() == name)
                return index;
        }
        return {};
    }

private slots:
    void rootOrder_data()
    {
        QTest::addColumn<PlatformOs>("os");
        QTest::addColumn<KnownFolders>("known");
        QTest::addColumn<QList<VolumeInfo>>("volumes");
        QTest::addColumn<QStringList>("missing");
        QTest::addColumn<QStringList>("expectedPaths");
        QTest::addColumn<QStringList>("expectedLabels");

        QTest::newRow("windows")
            << PlatformOs::Windows
            << KnownFolders{QStringLiteral("C:/Users/Ann"), QStringLiteral("C:/Users/Ann/Desktop"),
                            QStringLiteral("D:/Docs"), QStringLiteral("C:/Users/Ann/Downloads")}
            << QList<VolumeInfo>{volume(QStringLiteral("D:/"), QStringLiteral("Data")),
                                 volume(QStringLiteral("C:/"), QStringLiteral("System")),
                                 volume(QStringLiteral("C:/Mount/Disk")),
                                 volume(QStringLiteral("E:/"))}
            << QStringList{QStringLiteral("C:/Users/Ann/Downloads")}
            << QStringList{QStringLiteral("C:/Users/Ann"), QStringLiteral("C:/Users/Ann/Desktop"),
                           QStringLiteral("D:/Docs"), QStringLiteral("C:/"),
                           QStringLiteral("D:/"), QStringLiteral("E:/")}
            << QStringList{{}, {}, {}, QStringLiteral("System (C:)"), QStringLiteral("Data (D:)"),
                           QStringLiteral("E:")};

        // The same result on every host: drive forms "X:", "X:\" and "x:/", and backslashes.
        QTest::newRow("windows-drive-forms")
            << PlatformOs::Windows
            << KnownFolders{QStringLiteral("C:\\Users\\Ann\\"), {}, {}, {}}
            << QList<VolumeInfo>{volume(QStringLiteral("e:/")),
                                 volume(QStringLiteral("D:\\"), QStringLiteral("Data")),
                                 volume(QStringLiteral("C:")),
                                 volume(QStringLiteral("C:\\Mount\\Disk\\"))}
            << QStringList{}
            << QStringList{QStringLiteral("C:/Users/Ann"), QStringLiteral("C:/"),
                           QStringLiteral("D:/"), QStringLiteral("E:/")}
            << QStringList{{}, QStringLiteral("C:"), QStringLiteral("Data (D:)"),
                           QStringLiteral("E:")};

        QTest::newRow("linux")
            << PlatformOs::Linux
            << KnownFolders{QStringLiteral("/home/ann"), QStringLiteral("/home/ann/Desktop"),
                            QStringLiteral("/home/ann/Documents"), QStringLiteral("/home/ann/Downloads")}
            << QList<VolumeInfo>{volume(QStringLiteral("/")), volume(QStringLiteral("/boot")),
                                 volume(QStringLiteral("/run/user/1000")),
                                 volume(QStringLiteral("/snap/core/1")),
                                 volume(QStringLiteral("/media/ann/USB"), QStringLiteral("USB")),
                                 volume(QStringLiteral("/mnt/backup"))}
            << QStringList{}
            << QStringList{QStringLiteral("/home/ann"), QStringLiteral("/"),
                           QStringLiteral("/media/ann/USB"), QStringLiteral("/mnt/backup")}
            << QStringList{{}, QStringLiteral("/"), QStringLiteral("USB"), QStringLiteral("backup")};

        QTest::newRow("macos")
            << PlatformOs::MacOS
            << KnownFolders{QStringLiteral("/Users/ann"), QStringLiteral("/Users/ann/Desktop"),
                            QStringLiteral("/Users/ann/Documents"), QStringLiteral("/Users/ann/Downloads")}
            << QList<VolumeInfo>{volume(QStringLiteral("/")),
                                 volume(QStringLiteral("/System/Volumes/Data")),
                                 volume(QStringLiteral("/Volumes/Photos"), QStringLiteral("Photos"))}
            << QStringList{}
            << QStringList{QStringLiteral("/Users/ann"), QStringLiteral("/"),
                           QStringLiteral("/Volumes/Photos")}
            << QStringList{{}, QStringLiteral("/"), QStringLiteral("Photos")};
    }

    void rootOrder()
    {
        QFETCH(PlatformOs, os);
        QFETCH(KnownFolders, known);
        QFETCH(QList<VolumeInfo>, volumes);
        QFETCH(QStringList, missing);
        QFETCH(QStringList, expectedPaths);
        QFETCH(QStringList, expectedLabels);

        const QList<TreeRoot> roots = folderTreeRoots(
            os, known, volumes, [&](const QString &path) { return !missing.contains(path); });
        QCOMPARE(rootPaths(roots), expectedPaths);
        QStringList labels;
        for (const TreeRoot &root : roots)
            labels << root.label;
        QCOMPARE(labels, expectedLabels);
        QCOMPARE(roots.first().kind, TreeRootKind::Home);
        if (os == PlatformOs::Windows && !known.desktop.isEmpty()) {
            QCOMPARE(roots[1].kind, TreeRootKind::Desktop);
            QCOMPARE(roots[2].kind, TreeRootKind::Documents);
        }
    }

    void currentRootsStartWithHome()
    {
        const QList<TreeRoot> roots = currentFolderTreeRoots();
        QVERIFY(!roots.isEmpty());
        QCOMPARE(roots.first().kind, TreeRootKind::Home);
        QVERIFY(std::any_of(roots.begin(), roots.end(),
                            [](const TreeRoot &root) { return root.kind == TreeRootKind::Volume; }));
    }

    void lazyReadFoldersOnlySortedAndHiddenFiltered()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path();
        for (const char *name : {"b", "folder10", "a", "folder2", "a/inner"})
            QVERIFY(makeFolder(root + QLatin1Char('/') + QLatin1String(name)));
        QFile file(root + QStringLiteral("/file.txt"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        const QString hidden = makeHiddenFolder(root, QStringLiteral("hid"));
        QVERIFY(!hidden.isEmpty());

        FolderTreeModel model(m_registry);
        model.setTexts({{}, {}, {}, {}, QStringLiteral("reading")});
        model.setRoots(oneRoot(root));
        const QModelIndex rootIndex = model.index(0, 0);
        QCOMPARE(model.rowCount(rootIndex), 0);
        QVERIFY(model.hasChildren(rootIndex)); // an arrow before the first read
        QCOMPARE(model.readsStarted(), 0);     // nothing read before expanding

        model.expand(rootIndex);
        // While reading: one "reading" child.
        QCOMPARE(model.rowCount(rootIndex), 1);
        QVERIFY(model.index(0, 0, rootIndex).data(FolderTreeModel::IsPlaceholderRole).toBool());
        QCOMPARE(model.index(0, 0, rootIndex).data().toString(), QStringLiteral("reading"));
        QVERIFY(!model.hasChildren(model.index(0, 0, rootIndex)));
        QTRY_VERIFY(model.isIdle());

        QCOMPARE(childNames(model, rootIndex),
                 (QStringList{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("folder2"),
                              QStringLiteral("folder10")}));
        QCOMPARE(model.readsStarted(), 1);
        // Children are not read until they are expanded.
        const QModelIndex a = child(model, rootIndex, QStringLiteral("a"));
        QCOMPARE(model.rowCount(a), 0);
        QVERIFY(model.hasChildren(a));
        QCOMPARE(a.data(FolderTreeModel::PathRole).toString(), root + QStringLiteral("/a"));

        // Hidden folders: re-filtered without reading again.
        model.setShowHidden(true);
        QVERIFY(childNames(model, rootIndex).contains(hidden));
        QCOMPARE(childNames(model, rootIndex).size(), 5);
        model.setShowHidden(false);
        QVERIFY(!childNames(model, rootIndex).contains(hidden));
        QCOMPARE(model.readsStarted(), 1);

        // A folder without subfolders loses its arrow after its read.
        const QModelIndex b = child(model, rootIndex, QStringLiteral("b"));
        model.expand(b);
        QTRY_VERIFY(model.isIdle());
        QVERIFY(!model.hasChildren(child(model, rootIndex, QStringLiteral("b"))));
    }

    void unreadableFolderShowsNoChildren()
    {
        QTemporaryDir dir;
        FolderTreeModel model(m_registry);
        expandRoot(model, dir.path() + QStringLiteral("/missing"));
        QCOMPARE(model.rowCount(model.index(0, 0)), 0);
        QVERIFY(!model.hasChildren(model.index(0, 0)));
    }

    void expandingAgainRereadsAndKeepsBranches()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        QVERIFY(makeFolder(root + QStringLiteral("/a/x")));
        FolderTreeModel model(m_registry);
        expandRoot(model, root);
        model.expand(child(model, model.index(0, 0), QStringLiteral("a")));
        QTRY_VERIFY(model.isIdle());

        model.collapse(model.index(0, 0));
        QVERIFY(makeFolder(root + QStringLiteral("/b")));
        model.expand(model.index(0, 0));
        QTRY_VERIFY(model.isIdle());
        QCOMPARE(childNames(model, model.index(0, 0)), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
        // "a" is the same node, still expanded, its child still there.
        const QModelIndex a = child(model, model.index(0, 0), QStringLiteral("a"));
        QVERIFY(model.isExpanded(a));
        QCOMPARE(childNames(model, a), QStringList{QStringLiteral("x")});
    }

    void followDeepFolderExpandsOnlyItsPath()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        QString deep = root;
        QStringList levels;
        for (int i = 0; i < 30; ++i) {
            deep += QStringLiteral("/d%1").arg(i);
            levels << deep;
            QVERIFY(makeFolder(deep + QStringLiteral("_sibling")));
        }
        QVERIFY(makeFolder(deep));
        QVERIFY(makeFolder(root + QStringLiteral("/other/x")));

        FolderTreeModel model(m_registry);
        expandRoot(model, root);
        model.expand(child(model, model.index(0, 0), QStringLiteral("other")));
        QTRY_VERIFY(model.isIdle());

        QSignalSpy reveal(&model, &FolderTreeModel::revealRequested);
        model.followPath(deep);
        QTRY_VERIFY(model.isIdle());

        QStringList expected{root, root + QStringLiteral("/other")};
        expected += levels.mid(0, 29); // the path to the folder, not the folder itself
        QStringList actual = model.expandedPaths();
        actual.sort();
        expected.sort();
        QCOMPARE(actual, expected);
        QCOMPARE(model.selectedPath(), deep);
        QCOMPARE(model.currentPath(), deep);
        QCOMPARE(reveal.count(), 1);
        const QModelIndex selected = model.selectedIndex();
        QVERIFY(selected.isValid());
        QCOMPARE(reveal.first().first().value<QModelIndex>(), selected);

        // The current path marks: every node from the root to the folder, nothing else.
        int marked = 0;
        for (QModelIndex index = selected; index.isValid(); index = index.parent()) {
            QVERIFY(index.data(FolderTreeModel::OnCurrentPathRole).toBool());
            ++marked;
        }
        QCOMPARE(marked, 31); // the root and d0 ... d29
        const QModelIndex other = child(model, model.index(0, 0), QStringLiteral("other"));
        QVERIFY(!other.data(FolderTreeModel::OnCurrentPathRole).toBool());
        const QModelIndex sibling = child(model, model.index(0, 0), QStringLiteral("d0_sibling"));
        QVERIFY(!sibling.data(FolderTreeModel::OnCurrentPathRole).toBool());
        QVERIFY(model.isExpanded(other)); // other branches stay as they are
    }

    void followMissingFolderChangesNothingVisible()
    {
        QTemporaryDir dir;
        QVERIFY(makeFolder(dir.path() + QStringLiteral("/a")));
        FolderTreeModel model(m_registry);
        expandRoot(model, dir.path());
        model.followPath(dir.path() + QStringLiteral("/a"));
        QTRY_VERIFY(model.isIdle());
        const QStringList expanded = model.expandedPaths();

        QSignalSpy reveal(&model, &FolderTreeModel::revealRequested);
        model.followPath(dir.path() + QStringLiteral("/a/gone/deeper"));
        QTRY_VERIFY(model.isIdle());
        QCOMPARE(reveal.count(), 0);
        QCOMPARE(model.expandedPaths(), expanded);
        QCOMPARE(model.selectedPath(), dir.path() + QStringLiteral("/a"));
    }

    void linkBackToAncestorIsNotFollowed_data()
    {
        QTest::addColumn<bool>("rootThroughLink");
        QTest::newRow("plain") << false;
        // The tree root is reached through a link (as macOS /var -> /private/var).
        QTest::newRow("root-through-link") << true;
    }

    void linkBackToAncestorIsNotFollowed()
    {
        QFETCH(bool, rootThroughLink);
        QTemporaryDir dir;
        const QString base = dir.path();
        const QString real = base + QStringLiteral("/real");
        const QString via = base + QStringLiteral("/via");
        QVERIFY(makeFolder(real + QStringLiteral("/a/b")));
        QVERIFY(makeFolder(real + QStringLiteral("/target/t1")));
        if (!duo::tests::makeSymbolicLink(real, real + QStringLiteral("/a/b/loop"))
            || !duo::tests::makeSymbolicLink(real + QStringLiteral("/target"),
                                             real + QStringLiteral("/a/fine"))
            || (rootThroughLink && !duo::tests::makeSymbolicLink(real, via)))
            QSKIP("Symbolic links cannot be created here");
        const QString root = rootThroughLink ? via : real;

        FolderTreeModel model(m_registry);
        expandRoot(model, root);
        const QModelIndex a = child(model, model.index(0, 0), QStringLiteral("a"));
        model.expand(a);
        QTRY_VERIFY(model.isIdle());

        // A link to an unrelated folder: marked, can be expanded.
        const QModelIndex fine = child(model, a, QStringLiteral("fine"));
        QVERIFY(fine.data(FolderTreeModel::IsLinkRole).toBool());
        model.expand(fine);
        QTRY_VERIFY(model.isIdle());
        QCOMPARE(childNames(model, child(model, a, QStringLiteral("fine"))), QStringList{QStringLiteral("t1")});

        // A link back to an ancestor: marked, never followed.
        const QModelIndex b = child(model, a, QStringLiteral("b"));
        model.expand(b);
        QTRY_VERIFY(model.isIdle());
        const QModelIndex loop = child(model, b, QStringLiteral("loop"));
        QVERIFY(loop.data(FolderTreeModel::IsLinkRole).toBool());
        model.expand(loop);
        QTRY_VERIFY(model.isIdle());
        const QModelIndex loopAfter = child(model, child(model, a, QStringLiteral("b")), QStringLiteral("loop"));
        QCOMPARE(model.rowCount(loopAfter), 0);
        QVERIFY(!model.hasChildren(loopAfter));

        // Remove the links themselves, so the folder can be cleaned up.
        for (const QString &link : {real + QStringLiteral("/a/b/loop"),
                                    real + QStringLiteral("/a/fine"), via}) {
            QDir().rmdir(link);
            QFile::remove(link);
        }
    }

    void stateIsPerPaneAndSharedByTabs()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        for (const char *name : {"one/x", "two/y", "right"})
            QVERIFY(makeFolder(root + QLatin1Char('/') + QLatin1String(name)));
        const QString one = root + QStringLiteral("/one/x");
        const QString two = root + QStringLiteral("/two/y");

        WindowLayoutState state(workspaceWith({one, two}, root + QStringLiteral("/right")));
        ListSettings settings;
        const auto roots = [root] { return oneRoot(root); };
        PaneTree left(state, PaneSide::Left, settings, m_registry, roots);
        PaneTree right(state, PaneSide::Right, settings, m_registry, roots);
        QVERIFY(!left.isVisible());
        QVERIFY(!right.isVisible());

        left.setVisible(true);
        left.setWidth(260);
        QTRY_VERIFY(left.hasRoots() && left.model()->isIdle());
        QCOMPARE(left.model()->selectedPath(), one);
        QVERIFY(state.treeState(PaneSide::Left).expandedPaths.contains(root + QStringLiteral("/one")));
        QCOMPARE(state.treeState(PaneSide::Left).selectedPath, one);

        // Another tab of the same pane: the tree stays shown, same width, same branches, and
        // follows the new tab's folder.
        state.setActiveTabIndex(PaneSide::Left, 1);
        QVERIFY(left.isVisible());
        QCOMPARE(left.width(), 260);
        QTRY_VERIFY(left.model()->isIdle());
        QCOMPARE(left.model()->selectedPath(), two);
        const QStringList expanded = state.treeState(PaneSide::Left).expandedPaths;
        QVERIFY(expanded.contains(root + QStringLiteral("/one")));
        QVERIFY(expanded.contains(root + QStringLiteral("/two")));

        // The other pane has its own state.
        QVERIFY(!right.isVisible());
        QCOMPARE(right.width(), 0);
        QVERIFY(state.treeState(PaneSide::Right).expandedPaths.isEmpty());
        QVERIFY(!right.hasRoots()); // nothing read while never shown

        // Swapping the panes swaps the tree states too.
        QSignalSpy leftChanged(&left, &PaneTree::stateChanged);
        state.swapPanes();
        QVERIFY(!left.isVisible());
        QVERIFY(right.isVisible());
        QCOMPARE(right.width(), 260);
        QVERIFY(leftChanged.count() >= 1);
        QTRY_VERIFY(right.hasRoots() && right.model()->isIdle());
        QCOMPARE(right.model()->selectedPath(), two);
        QVERIFY(right.model()->expandedPaths().contains(root + QStringLiteral("/one")));
    }

    void treeStaysForTabWithoutFolder()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        QVERIFY(makeFolder(root + QStringLiteral("/a")));
        Workspace workspace = workspaceWith({root + QStringLiteral("/a")}, root);
        workspace.left.tabSets[0].tabs.emplace_back(SearchTarget{root, QStringLiteral("*.txt")});
        WindowLayoutState state(std::move(workspace));
        ListSettings settings;
        PaneTree tree(state, PaneSide::Left, settings, m_registry, [root] { return oneRoot(root); });
        tree.setVisible(true);
        QTRY_VERIFY(tree.hasRoots() && tree.model()->isIdle());
        const QStringList expanded = tree.model()->expandedPaths();

        QSignalSpy reveal(tree.model(), &FolderTreeModel::revealRequested);
        state.setActiveTabIndex(PaneSide::Left, 1); // a search tab
        QTRY_VERIFY(tree.model()->isIdle());
        QCOMPARE(reveal.count(), 0);
        QCOMPARE(tree.model()->selectedPath(), root + QStringLiteral("/a"));
        QCOMPARE(tree.model()->expandedPaths(), expanded);
    }

    void openingNodeNavigatesCurrentTabOnce()
    {
        QTemporaryDir dir;
        const QString root = dir.path();
        QVERIFY(makeFolder(root + QStringLiteral("/a/b")));
        WindowLayoutState state(workspaceWith({root}, root));
        ListSettings settings;
        PaneTree tree(state, PaneSide::Left, settings, m_registry, [root] { return oneRoot(root); });
        tree.setVisible(true);
        QTRY_VERIFY(tree.hasRoots() && tree.model()->isIdle());
        FolderTreeModel &model = *tree.model();
        model.expand(model.index(0, 0));
        QTRY_VERIFY(model.isIdle());
        const QModelIndex a = child(model, model.index(0, 0), QStringLiteral("a"));
        const QUuid tabId = state.activeTab(PaneSide::Left)->id();

        QSignalSpy changed(&state, &WindowLayoutState::changed);
        tree.open(a);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(state.activeTab(PaneSide::Left)->id(), tabId); // the current tab
        QCOMPARE(activeFolderPath(state.pane(PaneSide::Left)), root + QStringLiteral("/a"));
        QTRY_VERIFY(model.isIdle());
        QCOMPARE(model.selectedPath(), root + QStringLiteral("/a"));
        QVERIFY(model.selectedIndex().data(FolderTreeModel::OnCurrentPathRole).toBool());

        // Opening the folder the tab already shows changes nothing.
        tree.open(model.selectedIndex());
        QCOMPARE(changed.count(), 1);
    }
};

QTEST_GUILESS_MAIN(TestFolderTree)
#include "tst_folder_tree.moc"
