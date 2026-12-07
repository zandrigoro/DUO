#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/navigation/pane_navigator.h"
#include "duo/core/navigation/typed_path.h"
#include "duo/core/targets/target_comparer.h"
#include "duo/core/tree/folder_tree_model.h"
#include "duo/core/tree/pane_tree.h"
#include "test_support.h"

using namespace duo::core;

namespace {

Workspace workspaceAt(const QString &leftFolder, const QString &rightFolder)
{
    Workspace workspace;
    TabSet left;
    left.tabs.emplace_back(FolderTarget{leftFolder});
    workspace.left.tabSets.push_back(std::move(left));
    TabSet right;
    right.tabs.emplace_back(FolderTarget{rightFolder});
    workspace.right.tabSets.push_back(std::move(right));
    return workspace;
}

bool makeFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly);
}

int rowNamed(const FileListModel &model, const QString &name)
{
    for (int row = 0; row < model.rowCount(); ++row) {
        if (model.itemAt(row).name == name)
            return row;
    }
    return -1;
}

QString focusedName(const FileListModel &model)
{
    const int row = model.focusedRow();
    return row < 0 ? QString() : model.itemAt(row).name;
}

} // namespace

// A test folder:  root/ a/ (b/ (c/), x.txt), z/, top.txt
class Fixture
{
public:
    Fixture()
    {
        m_root = QDir::cleanPath(m_dir.path());
        QDir().mkpath(m_root + QStringLiteral("/a/b/c"));
        QDir().mkpath(m_root + QStringLiteral("/z"));
        makeFile(m_root + QStringLiteral("/a/x.txt"));
        makeFile(m_root + QStringLiteral("/top.txt"));
        state = std::make_unique<WindowLayoutState>(workspaceAt(m_root, m_root));
        list = std::make_unique<PaneList>(*state, PaneSide::Left, settings, registry);
        navigator = std::make_unique<PaneNavigator>(*state, *list, m_root + QStringLiteral("/z"));
    }

    bool valid() const { return m_dir.isValid(); }
    const QString &root() const { return m_root; }
    QString path(const char *relative) const
    {
        return m_root + QLatin1Char('/') + QString::fromUtf8(relative);
    }
    QString current() const { return activeFolderPath(state->pane(PaneSide::Left)); }
    bool ready() const { return list->status() == PaneList::Status::Ready; }

private:
    QTemporaryDir m_dir;
    QString m_root;

public:
    ListSettings settings;
    const FolderSourceRegistry registry = FolderSourceRegistry::withBuiltInProviders();
    std::unique_ptr<WindowLayoutState> state;
    std::unique_ptr<PaneList> list;
    std::unique_ptr<PaneNavigator> navigator;
};

class TestNavigation : public QObject
{
    Q_OBJECT

private slots:
    void intoAndOutOfFolders()
    {
        Fixture f;
        QVERIFY(f.valid());
        QTRY_VERIFY(f.ready());
        PaneNavigator &nav = *f.navigator;
        QSignalSpy changed(f.state.get(), &WindowLayoutState::changed);
        QVERIFY(!nav.canGoBack());
        QVERIFY(!nav.canGoForward());

        // Into "a": one notification; the first row is current after the read.
        nav.openItem(rowNamed(*f.list->model(), QStringLiteral("a")));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(f.current(), f.path("a"));
        QTRY_VERIFY(f.ready());
        QCOMPARE(f.list->model()->focusedRow(), 0);

        // A file row does nothing.
        nav.openItem(rowNamed(*f.list->model(), QStringLiteral("x.txt")));
        QCOMPARE(changed.count(), 1);

        nav.openItem(rowNamed(*f.list->model(), QStringLiteral("b")));
        QCOMPARE(changed.count(), 2);
        QTRY_VERIFY(f.ready());

        // Back, back: one notification each, then nothing more to go back to.
        QVERIFY(nav.canGoBack());
        nav.goBack();
        QCOMPARE(changed.count(), 3);
        QCOMPARE(f.current(), f.path("a"));
        nav.goBack();
        QCOMPARE(changed.count(), 4);
        QCOMPARE(f.current(), f.root());
        QVERIFY(!nav.canGoBack());
        nav.goBack();
        QCOMPARE(changed.count(), 4); // no-op

        // Forward twice, then a no-op.
        QVERIFY(nav.canGoForward());
        nav.goForward();
        nav.goForward();
        QCOMPARE(changed.count(), 6);
        QCOMPARE(f.current(), f.path("a/b"));
        nav.goForward();
        QCOMPARE(changed.count(), 6);

        // Up: one notification per level.
        QVERIFY(nav.canGoUp());
        nav.goUp();
        QCOMPARE(changed.count(), 7);
        QCOMPARE(f.current(), f.path("a"));
        QVERIFY(!nav.canGoForward()); // up is a new place: the forward entries are dropped

        // A row out of range does nothing.
        nav.openItem(-1);
        nav.openItem(10000);
        QCOMPARE(changed.count(), 7);
    }

    void upAtRootDoesNothing()
    {
        Fixture f;
        QVERIFY(f.valid());
        const QString root = QDir::rootPath(); // "/" or the system drive "C:/"
        f.state->navigateActiveTab(PaneSide::Left, FolderTarget{root});
        QSignalSpy changed(f.state.get(), &WindowLayoutState::changed);
        QVERIFY(!f.navigator->canGoUp());
        f.navigator->goUp();
        QCOMPARE(changed.count(), 0);
        QCOMPARE(f.current(), root);
    }

    void selectionAfterBackAndUpIsFolderCameFrom()
    {
        Fixture f;
        QVERIFY(f.valid());
        QTRY_VERIFY(f.ready());
        PaneNavigator &nav = *f.navigator;
        FileListModel &model = *f.list->model();

        // Into a/b/c, then up: "c" is focused in b; up again: "b" in a.
        f.state->navigateActiveTab(PaneSide::Left, FolderTarget{f.path("a/b/c")});
        QTRY_VERIFY(f.ready());
        nav.goUp();
        QTRY_VERIFY(f.ready());
        QCOMPARE(focusedName(model), QStringLiteral("c"));
        nav.goUp();
        QTRY_VERIFY(f.ready());
        QCOMPARE(focusedName(model), QStringLiteral("b"));
        // Backspace twice and Enter brings you back where you were: up, then open the focus.
        nav.goUp();
        QTRY_VERIFY(f.ready());
        QCOMPARE(focusedName(model), QStringLiteral("a"));
        nav.openItem(model.focusedRow());
        QCOMPARE(f.current(), f.path("a"));

        // Back from a deeper folder to an ancestor: the first folder below it on the way.
        f.state->navigateActiveTab(PaneSide::Left, FolderTarget{f.path("a/b/c")});
        QTRY_VERIFY(f.ready());
        f.state->navigateActiveTab(PaneSide::Left, FolderTarget{f.root()});
        QTRY_VERIFY(f.ready());
        QCOMPARE(focusedName(model), QStringLiteral("a")); // a tree click on an ancestor too
        f.state->navigateActiveTab(PaneSide::Left, FolderTarget{f.path("z")});
        QTRY_VERIFY(f.ready());
        nav.goBack(); // to root, coming from z
        QTRY_VERIFY(f.ready());
        QCOMPARE(focusedName(model), QStringLiteral("z"));

        // Forward into a folder that is not an ancestor: the first row.
        nav.goForward();
        QTRY_VERIFY(f.ready());
        QCOMPARE(model.focusedRow(), -1); // z is empty
        nav.goBack();
        QTRY_VERIFY(f.ready());
        nav.openItem(rowNamed(model, QStringLiteral("a")));
        QTRY_VERIFY(f.ready());
        QCOMPARE(model.focusedRow(), 0);
    }

    void historyListOrderAndJump()
    {
        Fixture f;
        QVERIFY(f.valid());
        PaneNavigator &nav = *f.navigator;
        QVERIFY(nav.previousPlaces().isEmpty());
        f.state->navigateActiveTab(PaneSide::Left, FolderTarget{f.path("a")});
        f.state->navigateActiveTab(PaneSide::Left, FolderTarget{f.path("a/b")});
        f.state->navigateActiveTab(PaneSide::Left, FolderTarget{f.path("z")});

        const QStringList expected{QDir::toNativeSeparators(f.path("a/b")),
                                   QDir::toNativeSeparators(f.path("a")),
                                   QDir::toNativeSeparators(f.root())};
        QCOMPARE(nav.previousPlaces(), expected);

        QSignalSpy changed(f.state.get(), &WindowLayoutState::changed);
        nav.goToHistoryEntry(1); // the second previous place
        QCOMPARE(changed.count(), 1);
        QCOMPARE(f.current(), f.path("a"));
        QCOMPARE(nav.previousPlaces(), QStringList{QDir::toNativeSeparators(f.root())});
        QVERIFY(nav.canGoForward());
        nav.goForward();
        QCOMPARE(f.current(), f.path("a/b"));
        nav.goForward();
        QCOMPARE(f.current(), f.path("z"));
        QCOMPARE(changed.count(), 3);

        // Out of range: nothing.
        nav.goToHistoryEntry(3);
        nav.goToHistoryEntry(-1);
        QCOMPARE(changed.count(), 3);
        QCOMPARE(f.current(), f.path("z"));
    }

    void typedPaths()
    {
        Fixture f;
        QVERIFY(f.valid());
        QTRY_VERIFY(f.ready());
        PaneNavigator &nav = *f.navigator;
        QSignalSpy changed(f.state.get(), &WindowLayoutState::changed);

        // An existing folder, native separators, spaces and quotes around it.
        const QString b = QStringLiteral("  \"") + QDir::toNativeSeparators(f.path("a/b"))
                          + QStringLiteral("\"  ");
        QCOMPARE(nav.navigateToTypedPath(b), TypedPathResult::Folder);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(f.current(), f.path("a/b"));

        // Relative to the current folder, with the other separator and "..".
        QCOMPARE(nav.navigateToTypedPath(QStringLiteral("..\\..\\z")), TypedPathResult::Folder);
        QCOMPARE(f.current(), f.path("z"));
        QCOMPARE(nav.navigateToTypedPath(QStringLiteral("../a/b/c")), TypedPathResult::Folder);
        QCOMPARE(f.current(), f.path("a/b/c"));

        // "~" is the home folder (z here); "~/.." its parent.
        QCOMPARE(nav.navigateToTypedPath(QStringLiteral("~")), TypedPathResult::Folder);
        QCOMPARE(f.current(), f.path("z"));
        QCOMPARE(nav.navigateToTypedPath(QStringLiteral("'~/../a'")), TypedPathResult::Folder);
        QCOMPARE(f.current(), f.path("a"));
        QCOMPARE(changed.count(), 5);

        // The same folder again: no move.
        QCOMPARE(nav.navigateToTypedPath(f.path("a")), TypedPathResult::Folder);
        QCOMPARE(changed.count(), 5);

        // A file: its folder, the file focused.
        QCOMPARE(nav.navigateToTypedPath(f.path("top.txt")), TypedPathResult::File);
        QCOMPARE(f.current(), f.root());
        QCOMPARE(changed.count(), 6);
        QTRY_VERIFY(f.ready());
        QCOMPARE(focusedName(*f.list->model()), QStringLiteral("top.txt"));
        // A file of the folder already shown: only the focus moves.
        QSignalSpy focusMoved(f.list->model(), &FileListModel::focusMoved);
        QCOMPARE(nav.navigateToTypedPath(QStringLiteral("a")), TypedPathResult::Folder);
        QTRY_VERIFY(f.ready());
        QCOMPARE(nav.navigateToTypedPath(QStringLiteral("x.txt")), TypedPathResult::File);
        QCOMPARE(changed.count(), 7);
        QCOMPARE(focusMoved.count(), 1);
        QCOMPARE(focusedName(*f.list->model()), QStringLiteral("x.txt"));

        // Wrong paths: an error, the history unchanged.
        const QStringList backBefore = nav.previousPlaces();
        for (const QString &wrong :
             {QStringLiteral("no-such-folder"), f.path("a/nothing/here"), QStringLiteral("   "),
              QStringLiteral("\"\"")}) {
            QCOMPARE(nav.navigateToTypedPath(wrong), TypedPathResult::NotFound);
        }
        QCOMPARE(changed.count(), 7);
        QCOMPARE(f.current(), f.path("a"));
        QCOMPARE(nav.previousPlaces(), backBefore);
    }

    void typedPathCaseFollowsTheDisk()
    {
        Fixture f;
        QVERIFY(f.valid());
        QVERIFY(QDir().mkpath(f.path("Mixed/Inner")));
        const QString typed = f.root() + QStringLiteral("/mIXED/inner");
        const TypedPathResult result = f.navigator->navigateToTypedPath(typed);
        if (duo::tests::isLinux()) {
            // Case-sensitive disk: another spelling is another (missing) folder.
            QCOMPARE(result, TypedPathResult::NotFound);
            QCOMPARE(f.current(), f.root());
        } else {
            // Windows (NTFS) and macOS (APFS, default): the folder, spelled as on the disk.
            QCOMPARE(result, TypedPathResult::Folder);
            QVERIFY(f.current().endsWith(QStringLiteral("/Mixed/Inner")));
            QVERIFY(TargetComparer::standard().pathsEqual(f.current(), f.path("Mixed/Inner")));
        }
    }

    void resolveTypedPathRules_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("current");
        QTest::addColumn<QString>("expected");
        QTest::newRow("absolute") << "/usr/lib/" << "/home" << "/usr/lib";
        QTest::newRow("spaces-quotes") << "  \"/usr/my lib\" " << "/home" << "/usr/my lib";
        QTest::newRow("single-quotes") << "'/usr'" << "/" << "/usr";
        QTest::newRow("relative") << "docs/../src" << "/work" << "/work/src";
        QTest::newRow("dot-dot") << ".." << "/work/a" << "/work";
        QTest::newRow("home") << "~" << "/work" << "/home/ann";
        QTest::newRow("home-sub") << "~\\Music" << "/work" << "/home/ann/Music";
        QTest::newRow("tilde-name") << "~x" << "/work" << "/work/~x";
        QTest::newRow("drive") << "d:" << "C:/Users" << "d:/";
        QTest::newRow("drive-backslash") << "C:\\Windows\\System32\\" << "/x"
                                         << "C:/Windows/System32";
        QTest::newRow("drive-up") << "C:\\Windows\\.." << "/x" << "C:/";
        QTest::newRow("drive-rooted") << "\\Temp" << "D:/Work" << "D:/Temp";
        QTest::newRow("unix-rooted") << "\\tmp" << "/home" << "/tmp";
        QTest::newRow("empty") << "  " << "/work" << "";
        QTest::newRow("empty-quotes") << "\"\"" << "/work" << "";
        QTest::newRow("relative-no-current") << "docs" << "" << "";
    }

    void resolveTypedPathRules()
    {
        QFETCH(QString, text);
        QFETCH(QString, current);
        QFETCH(QString, expected);
        QCOMPARE(resolveTypedPath(text, current, QStringLiteral("/home/ann")), expected);
    }

    void treeFollowsEachMoveOnce()
    {
        Fixture f;
        QVERIFY(f.valid());
        const QString root = f.root();
        PaneTree tree(*f.state, PaneSide::Left, f.settings, f.registry, [root] {
            return QList<TreeRoot>{TreeRoot{TreeRootKind::Volume, root, QStringLiteral("T")}};
        });
        tree.setVisible(true);
        QTRY_VERIFY(tree.hasRoots() && tree.model()->isIdle());
        QTRY_VERIFY(f.ready());
        QSignalSpy reveal(tree.model(), &FolderTreeModel::revealRequested);
        PaneNavigator &nav = *f.navigator;

        const auto expectFollowed = [&](const QString &path, int reveals) {
            QTRY_VERIFY(tree.model()->isIdle());
            QTRY_COMPARE(reveal.count(), reveals);
            QCOMPARE(tree.model()->selectedPath(), path);
        };
        nav.openItem(rowNamed(*f.list->model(), QStringLiteral("a")));
        expectFollowed(f.path("a"), 1);
        QCOMPARE(nav.navigateToTypedPath(QStringLiteral("b/c")), TypedPathResult::Folder);
        expectFollowed(f.path("a/b/c"), 2);
        nav.goBack();
        expectFollowed(f.path("a"), 3);
        nav.goForward();
        expectFollowed(f.path("a/b/c"), 4);
        nav.goUp();
        expectFollowed(f.path("a/b"), 5);
        nav.goToHistoryEntry(1); // a/b/c, a, root -> a
        expectFollowed(f.path("a"), 6);
        QTest::qWait(50);
        QCOMPARE(reveal.count(), 6);
    }
};

QTEST_GUILESS_MAIN(TestNavigation)
#include "tst_navigation.moc"
