#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/navigation/address_segments.h"
#include "duo/core/navigation/folder_drop_down.h"
#include "duo/core/navigation/pane_navigator.h"
#include "duo/core/navigation/short_path.h"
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

QStringList dropDownNames(const FolderDropDown &dropDown)
{
    QStringList names;
    for (int row = 0; row < dropDown.rowCount(); ++row)
        names << dropDown.nameAt(row);
    return names;
}

// A hidden folder: a leading dot on Linux and macOS, the hidden attribute on Windows.
QString makeHiddenFolder(const QString &parent, const QString &name)
{
    if (duo::tests::isWindows()) {
        const QString path = parent + QLatin1Char('/') + name;
        if (!QDir().mkpath(path)
            || !duo::tests::runWindowsCommand(
                {QStringLiteral("attrib"), QStringLiteral("+h"), QDir::toNativeSeparators(path)}))
            return {};
        return name;
    }
    const QString dotted = QLatin1Char('.') + name;
    return QDir().mkpath(parent + QLatin1Char('/') + dotted) ? dotted : QString();
}

using Segments = QList<AddressSegment>;

AddressSegment seg(const char *name, const char *path)
{
    return AddressSegment{QString::fromUtf8(name), QString::fromUtf8(path)};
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
    // --- Path shortening for the two-line rows (task 018-fix-2) ----------------------------
    // Width = number of characters, so the expected texts are exact.

    void shortPathKeepsTheRootAndTheLastFolders_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<int>("maxWidth");
        QTest::addColumn<QChar>("separator");
        QTest::addColumn<QString>("expected");
        // Written with "/" and turned into "\" by `w`, to keep the strings readable.
        const auto w = [](QString text) { return text.replace(QLatin1Char('/'), QLatin1Char('\\')); };
        const QChar win = QLatin1Char('\\');
        const QChar unix = QLatin1Char('/');
        const QString dots = QStringLiteral("\u2026");
        QTest::newRow("fits: unchanged")
            << w(QStringLiteral("C:/Users/me/Projects/DUO/src")) << 28 << win
            << w(QStringLiteral("C:/Users/me/Projects/DUO/src"));
        QTest::newRow("windows drive")
            << w(QStringLiteral("C:/Users/me/Projects/DUO/src")) << 22 << win
            << w(QStringLiteral("C:/") + dots + QStringLiteral("/Projects/DUO/src"));
        QTest::newRow("unc")
            << w(QStringLiteral("//server/share/a/bb/ccc")) << 20 << win
            << w(QStringLiteral("//server/share/") + dots + QStringLiteral("/ccc"));
        QTest::newRow("unix")
            << QStringLiteral("/home/me/projects/duo/src") << 18 << unix
            << QStringLiteral("/") + dots + QStringLiteral("/duo/src");
        QTest::newRow("only root...last fits")
            << w(QStringLiteral("C:/a/b/verylongname")) << 17 << win
            << w(QStringLiteral("C:/") + dots + QStringLiteral("/verylongname"));
        QTest::newRow("very long last name: cut at its end")
            << w(QStringLiteral("C:/a/b/verylongname")) << 10 << win
            << w(QStringLiteral("C:/") + dots + QStringLiteral("/very") + dots);
        QTest::newRow("one name after the root: cut at its end")
            << w(QStringLiteral("C:/averyverylongname")) << 10 << win
            << w(QStringLiteral("C:/averyv") + dots);
        QTest::newRow("nfc names")
            << w(QStringLiteral("C:/\u041F\u0430\u043F/\u0438\u0306")) << 100 << win
            << w(QStringLiteral("C:/\u041F\u0430\u043F/\u0439"));
        QTest::newRow("both separators in, native out (windows)")
            << QStringLiteral("C:/Users") + win + QStringLiteral("me/src") << 100 << win
            << w(QStringLiteral("C:/Users/me/src"));
        QTest::newRow("both separators in, native out (unix)")
            << QStringLiteral("/home") + win + QStringLiteral("me/src") << 100 << unix
            << QStringLiteral("/home/me/src");
        QTest::newRow("root only") << QStringLiteral("/") << 0 << unix << QStringLiteral("/");
    }

    void shortPathKeepsTheRootAndTheLastFolders()
    {
        QFETCH(QString, path);
        QFETCH(int, maxWidth);
        QFETCH(QChar, separator);
        QFETCH(QString, expected);
        const auto count = [](const QString &text) { return static_cast<int>(text.size()); };
        const QString result = shortPath(path, maxWidth, count, separator);
        QCOMPARE(result, expected);
        if (count(path) > maxWidth && maxWidth > 0)
            QVERIFY(count(result) <= maxWidth);
    }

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

    void addressSegmentsRules_data()
    {
        using duo::core::platform::PlatformOs;
        QTest::addColumn<QString>("path");
        QTest::addColumn<PlatformOs>("os");
        QTest::addColumn<Segments>("expected");
        QTest::newRow("win-deep") << "C:/Users/Ann/Docs" << PlatformOs::Windows
                                  << Segments{seg("C:", "C:/"), seg("Users", "C:/Users"),
                                              seg("Ann", "C:/Users/Ann"),
                                              seg("Docs", "C:/Users/Ann/Docs")};
        QTest::newRow("win-drive-root") << "C:/" << PlatformOs::Windows
                                        << Segments{seg("C:", "C:/")};
        QTest::newRow("win-drive-bare") << "d:" << PlatformOs::Windows
                                        << Segments{seg("D:", "D:/")};
        QTest::newRow("win-backslashes") << "d:\\Work\\src\\" << PlatformOs::Windows
                                         << Segments{seg("D:", "D:/"), seg("Work", "D:/Work"),
                                                     seg("src", "D:/Work/src")};
        QTest::newRow("win-unc") << "//server/share/a/b" << PlatformOs::Windows
                                 << Segments{seg("\\\\server\\share", "//server/share"),
                                             seg("a", "//server/share/a"),
                                             seg("b", "//server/share/a/b")};
        QTest::newRow("win-unc-root") << "\\\\server\\share" << PlatformOs::Windows
                                      << Segments{seg("\\\\server\\share", "//server/share")};
        QTest::newRow("win-unc-server-only") << "//server" << PlatformOs::Windows << Segments{};
        QTest::newRow("win-relative") << "Users/Ann" << PlatformOs::Windows << Segments{};
        QTest::newRow("linux-root") << "/" << PlatformOs::Linux << Segments{seg("/", "/")};
        QTest::newRow("linux-deep") << "/home/ann/My Music" << PlatformOs::Linux
                                    << Segments{seg("/", "/"), seg("home", "/home"),
                                                seg("ann", "/home/ann"),
                                                seg("My Music", "/home/ann/My Music")};
        QTest::newRow("mac-volume") << "/Volumes/USB" << PlatformOs::MacOS
                                    << Segments{seg("/", "/"), seg("Volumes", "/Volumes"),
                                                seg("USB", "/Volumes/USB")};
        QTest::newRow("linux-backslash-is-a-name") << "/tmp/a\\b" << PlatformOs::Linux
                                                   << Segments{seg("/", "/"), seg("tmp", "/tmp"),
                                                               seg("a\\b", "/tmp/a\\b")};
        QTest::newRow("linux-relative") << "home" << PlatformOs::Linux << Segments{};
        QTest::newRow("empty") << "" << PlatformOs::Linux << Segments{};
    }

    void addressSegmentsRules()
    {
        using duo::core::platform::PlatformOs;
        QFETCH(QString, path);
        QFETCH(PlatformOs, os);
        QFETCH(Segments, expected);
        QCOMPARE(addressSegments(path, os), expected);
    }

    void addressSegmentNamesAreNfcPathsAsOnDisk()
    {
        using duo::core::platform::PlatformOs;
        // "й" decomposed (macOS writes names like this): shown in NFC, the path as given.
        const QString decomposed = QStringLiteral("\u0438\u0306");
        const QString composed = QStringLiteral("\u0439");
        const QString path = QStringLiteral("/Users/") + decomposed;
        const Segments segments = addressSegments(path, PlatformOs::MacOS);
        QCOMPARE(segments.size(), 3);
        QCOMPARE(segments.last().name, composed);
        QCOMPARE(segments.last().path, path);
    }

    void segmentsOfTheCurrentFolder()
    {
        Fixture f;
        QVERIFY(f.valid());
        f.state->navigateActiveTab(PaneSide::Left, FolderTarget{f.path("a/b/c")});
        const Segments segments = f.navigator->segments();
        QVERIFY(segments.size() >= 4);
        QCOMPARE(segments.last().path, f.path("a/b/c"));
        QCOMPARE(segments.last().name, QStringLiteral("c"));
        QCOMPARE(segments[segments.size() - 3].path, f.path("a"));
        // The first segment is the root of the file system the folder is on.
        QVERIFY(QDir(segments.first().path).isRoot());
    }

    void segmentNavigation()
    {
        Fixture f;
        QVERIFY(f.valid());
        const QString root = f.root();
        PaneTree tree(*f.state, PaneSide::Left, f.settings, f.registry, [root] {
            return QList<TreeRoot>{TreeRoot{TreeRootKind::Volume, root, QStringLiteral("T")}};
        });
        tree.setVisible(true);
        f.state->navigateActiveTab(PaneSide::Left, FolderTarget{f.path("a/b/c")});
        QTRY_VERIFY(tree.hasRoots() && tree.model()->isIdle());
        QTRY_VERIFY(f.ready());
        QTRY_COMPARE(tree.model()->selectedPath(), f.path("a/b/c"));
        QSignalSpy changed(f.state.get(), &WindowLayoutState::changed);
        QSignalSpy reveal(tree.model(), &FolderTreeModel::revealRequested);
        PaneNavigator &nav = *f.navigator;
        const int last = static_cast<int>(nav.segments().size()) - 1;

        // The current folder's own segment and indexes out of range: nothing.
        nav.openSegment(last);
        nav.openSegment(last + 1);
        nav.openSegment(-1);
        QCOMPARE(changed.count(), 0);

        // The segment of "a" (two above): one move, "b" (the folder came from) focused, the
        // tree follows once.
        nav.openSegment(last - 2);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(f.current(), f.path("a"));
        QTRY_VERIFY(f.ready());
        QCOMPARE(focusedName(*f.list->model()), QStringLiteral("b"));
        QTRY_VERIFY(tree.model()->isIdle());
        QTRY_COMPARE(reveal.count(), 1);
        QCOMPARE(tree.model()->selectedPath(), f.path("a"));
        QVERIFY(nav.canGoBack());

        // An item of a drop-down: one move, the tree follows once.
        const auto dropDown = nav.dropDownFor(last - 2); // the folders of "a"
        QVERIFY(dropDown);
        QTRY_COMPARE(dropDown->status(), FolderDropDown::Status::Ready);
        QCOMPARE(dropDownNames(*dropDown), QStringList{QStringLiteral("b")});
        nav.openFolder(dropDown->pathAt(0));
        QCOMPARE(changed.count(), 2);
        QCOMPARE(f.current(), f.path("a/b"));
        QTRY_VERIFY(tree.model()->isIdle());
        QTRY_COMPARE(reveal.count(), 2);
        QCOMPARE(tree.model()->selectedPath(), f.path("a/b"));
        nav.openFolder({});
        QCOMPARE(changed.count(), 2);
        QTest::qWait(50);
        QCOMPARE(reveal.count(), 2);
    }

    void dropDownContents()
    {
        Fixture f;
        QVERIFY(f.valid());
        // root: a/ (b/ (c/), x.txt), z/, top.txt  + folder10, folder2, hidden
        for (const char *name : {"folder10", "folder2", "Abc"})
            QVERIFY(QDir().mkpath(f.path(name)));
        const QString hidden = makeHiddenFolder(f.root(), QStringLiteral("hid"));
        QVERIFY(!hidden.isEmpty());
        f.state->navigateActiveTab(PaneSide::Left, FolderTarget{f.path("a/b")});
        PaneNavigator &nav = *f.navigator;
        const int last = static_cast<int>(nav.segments().size()) - 1;

        // The folders of the root of the test folder: folders only, natural order; "a" is
        // marked (the next segment on the current path) and selected.
        const auto dropDown = nav.dropDownFor(last - 2);
        QVERIFY(dropDown);
        QCOMPARE(dropDown->folderPath(), f.root());
        QCOMPARE(dropDown->status(), FolderDropDown::Status::Reading);
        QCOMPARE(dropDown->rowCount(), 0);
        QSignalSpy status(dropDown.get(), &FolderDropDown::statusChanged);
        QTRY_COMPARE(dropDown->status(), FolderDropDown::Status::Ready);
        QCOMPARE(status.count(), 1);
        const QStringList expected{QStringLiteral("a"), QStringLiteral("Abc"),
                                   QStringLiteral("folder2"), QStringLiteral("folder10"),
                                   QStringLiteral("z")};
        QCOMPARE(dropDownNames(*dropDown), expected);
        QCOMPARE(dropDown->markedRow(), 0);
        QCOMPARE(dropDown->selectedRow(), 0);
        QVERIFY(dropDown->index(0).data(FolderDropDown::IsMarkedRole).toBool());
        QVERIFY(!dropDown->index(1).data(FolderDropDown::IsMarkedRole).toBool());
        QCOMPARE(dropDown->index(4).data(FolderDropDown::PathRole).toString(), f.path("z"));
        QCOMPARE(dropDown->totalCount(), 5);
        QVERIFY(!dropDown->showsSearchField()); // 10 or fewer

        // Hidden folders follow the list setting.
        f.settings.setShowHidden(true);
        QVERIFY(dropDownNames(*dropDown).contains(hidden));
        QCOMPARE(dropDown->totalCount(), 6);
        f.settings.setShowHidden(false);
        QCOMPARE(dropDownNames(*dropDown), expected);

        // The marked folder deeper in the list: selected when the list opens.
        f.state->navigateActiveTab(PaneSide::Left, FolderTarget{f.path("z")});
        const auto zList = nav.dropDownFor(static_cast<int>(nav.segments().size()) - 2);
        QTRY_COMPARE(zList->status(), FolderDropDown::Status::Ready);
        QCOMPARE(zList->markedRow(), 4);
        QCOMPARE(zList->selectedRow(), 4);
        // The current folder's own drop-down: nothing marked, the first row selected.
        const auto own = nav.dropDownFor(static_cast<int>(nav.segments().size()) - 1);
        QTRY_COMPARE(own->status(), FolderDropDown::Status::Ready);
        QCOMPARE(own->rowCount(), 0); // z is empty
        QCOMPARE(own->selectedRow(), -1);
        QVERIFY(!nav.dropDownFor(100));

        // Many folders: the search field.
        for (int i = 0; i < FolderDropDown::kSearchFieldAbove; ++i)
            QVERIFY(QDir().mkpath(f.path("z/n%1").arg(i)));
        FolderDropDown many(f.registry, f.settings);
        many.open(f.path("z"));
        QTRY_COMPARE(many.status(), FolderDropDown::Status::Ready);
        QCOMPARE(many.totalCount(), FolderDropDown::kSearchFieldAbove);
        QVERIFY(!many.showsSearchField());
        QVERIFY(QDir().mkpath(f.path("z/extra")));
        many.open(f.path("z"));
        QTRY_COMPARE(many.status(), FolderDropDown::Status::Ready);
        QVERIFY(many.showsSearchField());
    }

    void dropDownOfUnreadableFolder()
    {
        Fixture f;
        QVERIFY(f.valid());
        FolderDropDown missing(f.registry, f.settings);
        missing.open(f.path("no-such-folder"));
        QTRY_COMPARE(missing.status(), FolderDropDown::Status::Unavailable);
        QCOMPARE(missing.unavailableReason(), UnavailableReason::NotFound);
        QCOMPARE(missing.rowCount(), 0);
        QCOMPARE(missing.selectedRow(), -1);

        if (!duo::tests::isWindows()) {
            // A folder without read permission (not checked when running as root).
            const QString locked = f.path("locked");
            QVERIFY(QDir().mkpath(locked + QStringLiteral("/inner")));
            QVERIFY(QFile::setPermissions(locked, QFileDevice::WriteOwner));
            if (!QFileInfo(locked).isReadable()) {
                FolderDropDown denied(f.registry, f.settings);
                denied.open(locked);
                QTRY_COMPARE(denied.status(), FolderDropDown::Status::Unavailable);
                QCOMPARE(denied.unavailableReason(), UnavailableReason::AccessDenied);
            }
            QFile::setPermissions(locked, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                              | QFileDevice::ExeOwner);
        }
    }

    void dropDownFilter()
    {
        Fixture f;
        QVERIFY(f.valid());
        const QString decomposedName = QStringLiteral("\u0438\u0306\u043E\u0433\u0430"); // "йога", NFD
        for (const QString &name :
             {QStringLiteral("Alpha"), QStringLiteral("beta"), QStringLiteral("Gamma ALPHA"),
              decomposedName, QStringLiteral("Mojo")})
            QVERIFY(QDir().mkpath(f.root() + QStringLiteral("/list/") + name));
        FolderDropDown dropDown(f.registry, f.settings);
        dropDown.open(f.root() + QStringLiteral("/list"), QStringLiteral("Mojo"));
        QTRY_COMPARE(dropDown.status(), FolderDropDown::Status::Ready);
        QCOMPARE(dropDown.rowCount(), 5);
        const int mojo = static_cast<int>(dropDownNames(dropDown).indexOf(QStringLiteral("Mojo")));
        QCOMPARE(dropDown.selectedRow(), mojo);
        QSignalSpy selection(&dropDown, &FolderDropDown::selectionChanged);

        // Case-insensitive, anywhere in the name; the first match is selected.
        dropDown.setFilter(QStringLiteral("alp"));
        QCOMPARE(dropDownNames(dropDown),
                 (QStringList{QStringLiteral("Alpha"), QStringLiteral("Gamma ALPHA")}));
        QCOMPARE(dropDown.selectedRow(), 0);
        QCOMPARE(selection.count(), 1);
        dropDown.setFilter(QStringLiteral("MMA AL"));
        QCOMPARE(dropDownNames(dropDown), QStringList{QStringLiteral("Gamma ALPHA")});
        QCOMPARE(dropDown.selectedRow(), 0);

        // NFC: a composed "Й" typed finds the decomposed name on disk (the middle "о" too).
        dropDown.setFilter(QStringLiteral("\u0419"));
        QCOMPARE(dropDown.rowCount(), 1);
        QCOMPARE(dropDown.nameAt(0).normalized(QString::NormalizationForm_C),
                 QStringLiteral("\u0439\u043E\u0433\u0430"));
        dropDown.setFilter(QStringLiteral("\u0433\u0410"));
        QCOMPARE(dropDown.rowCount(), 1);

        // No match: no rows, nothing selected; moving does nothing.
        dropDown.setFilter(QStringLiteral("zzz"));
        QCOMPARE(dropDown.rowCount(), 0);
        QCOMPARE(dropDown.selectedRow(), -1);
        dropDown.moveSelection(1);
        QCOMPARE(dropDown.selectedRow(), -1);

        // Back to no filter: all rows, the marked folder selected again.
        dropDown.setFilter({});
        QCOMPARE(dropDown.rowCount(), 5);
        QCOMPARE(dropDown.selectedRow(), mojo);

        // Up and down stop at the ends.
        dropDown.setFilter(QStringLiteral("a"));
        const int matches = dropDown.rowCount();
        QVERIFY(matches >= 3);
        dropDown.moveSelection(-1);
        QCOMPARE(dropDown.selectedRow(), 0);
        dropDown.moveSelection(1);
        dropDown.moveSelection(1);
        QCOMPARE(dropDown.selectedRow(), 2);
        dropDown.moveSelection(100);
        QCOMPARE(dropDown.selectedRow(), matches - 1);
        QCOMPARE(dropDown.pathAt(dropDown.selectedRow()),
                 f.root() + QStringLiteral("/list/") + dropDown.nameAt(matches - 1));

        // A filter typed while reading is applied when the folders arrive.
        FolderDropDown early(f.registry, f.settings);
        early.open(f.root() + QStringLiteral("/list"));
        early.setFilter(QStringLiteral("BET"));
        QTRY_COMPARE(early.status(), FolderDropDown::Status::Ready);
        QCOMPARE(dropDownNames(early), QStringList{QStringLiteral("beta")});
        QCOMPARE(early.selectedRow(), 0);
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
