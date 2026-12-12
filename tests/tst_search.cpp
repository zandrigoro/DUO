// Task 035: search part 1. The name rule (NameMatcher), the name filter of the list, the walk of
// the subfolders (SubfolderSearch) and the search of a pane (PaneList).

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <memory>

#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/file_list_columns.h"
#include "duo/core/list/file_list_model.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/platform/directory_lister.h"
#include "duo/core/search/name_matcher.h"
#include "duo/core/search/subfolder_search.h"
#include "test_support.h"

using namespace duo::core;

namespace {

constexpr int kWaitMs = 20000;

FolderItem item(const QString &name, bool hidden = false)
{
    FolderItem result;
    result.name = name;
    result.isHidden = hidden;
    result.size = 1;
    return result;
}

bool writeFile(const QString &path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write("x") == 1;
}

Workspace workspaceWith(const QString &path, const QString &secondTab = {})
{
    const auto pane = [&path, &secondTab] {
        TabSet set;
        set.tabs.emplace_back(FolderTarget{path});
        if (!secondTab.isEmpty())
            set.tabs.emplace_back(FolderTarget{secondTab});
        PaneState state;
        state.tabSets.push_back(std::move(set));
        return state;
    };
    Workspace workspace;
    workspace.left = pane();
    workspace.right = pane();
    return workspace;
}

// The relative paths a search found, sorted.
QStringList pathsOf(const QList<FolderItem> &items)
{
    QStringList paths;
    for (const FolderItem &found : items)
        paths << found.relativePath();
    paths.sort();
    return paths;
}

// Runs a search to its end and returns what it found.
QList<FolderItem> searchAll(const QString &root, const QString &text, bool showHidden = false,
                            SubfolderSearch *search = nullptr)
{
    SubfolderSearch own;
    SubfolderSearch &used = search ? *search : own;
    QSignalSpy finished(&used, &SubfolderSearch::finished);
    used.start(root, NameMatcher(text), showHidden);
    if (!finished.wait(kWaitMs))
        qWarning("the search did not finish");
    return used.takeFound();
}

QStringList rowPaths(const FileListModel &model)
{
    QStringList paths;
    for (int row = 0; row < model.rowCount(); ++row)
        paths << model.itemAt(row).relativePath();
    paths.sort();
    return paths;
}

// Windows: hides a file or folder with "attrib +h"; elsewhere a leading dot is used instead.
bool hideOnWindows(const QString &path)
{
    return duo::tests::runWindowsCommand({QStringLiteral("attrib"), QStringLiteral("+h"), QDir::toNativeSeparators(path)});
}

} // namespace

class TestSearch : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        m_root = QDir(m_dir->path()).filePath(QStringLiteral("root"));
        QVERIFY(QDir().mkpath(m_root));
    }
    void cleanup()
    {
        if (m_locked.isEmpty())
            return;
        // Readable again, so the folder can be removed.
        if (duo::tests::isWindows())
            QProcess::execute(QStringLiteral("icacls"), {QDir::toNativeSeparators(m_locked), QStringLiteral("/remove:d"),
                                                         QStringLiteral("*S-1-1-0")});
        else
            QFile::setPermissions(m_locked, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        m_locked.clear();
    }

    // --- The name rule.

    void matchesPartOfName()
    {
        const NameMatcher matcher(QStringLiteral("port"));
        QVERIFY(matcher.matches(QStringLiteral("Report 2025.pdf")));
        QVERIFY(matcher.matches(QStringLiteral("port")));
        QVERIFY(!matcher.matches(QStringLiteral("Repo.rt")));
        QVERIFY(NameMatcher().matches(QStringLiteral("anything"))); // an empty text: every name
    }

    void foldsCaseWithUkrainianLetters()
    {
        QVERIFY(NameMatcher(QStringLiteral("ЗВІТ")).matches(QStringLiteral("звіт_грудень.docx")));
        QVERIFY(NameMatcher(QStringLiteral("звіт")).matches(QStringLiteral("ЗВІТ ДЛЯ БАНКУ.pdf")));
        QVERIFY(NameMatcher(QStringLiteral("ґанок")).matches(QStringLiteral("Ґанок.jpg")));
        QVERIFY(NameMatcher(QStringLiteral("ЇЖАК")).matches(QStringLiteral("їжак.png")));
        QVERIFY(NameMatcher(QStringLiteral("report")).matches(QStringLiteral("REPORT.TXT")));
        QVERIFY(!NameMatcher(QStringLiteral("звіт")).matches(QStringLiteral("зват.txt")));
    }

    void comparesNamesInNfc()
    {
        // "й" written as one character (NFC) and as "и" + a combining breve (NFD, as macOS may
        // store it).
        const QString nfc = QStringLiteral("Мій звіт.txt");
        const QString nfd = nfc.normalized(QString::NormalizationForm_D);
        QVERIFY(nfc != nfd);
        QVERIFY(NameMatcher(QStringLiteral("мій")).matches(nfd));
        QVERIFY(NameMatcher(QStringLiteral("мій").normalized(QString::NormalizationForm_D)).matches(nfc));
        QVERIFY(NameMatcher(QStringLiteral("мі?")).matches(nfd.left(nfd.indexOf(QLatin1Char(' ')))));
    }

    void wildcardsMatchTheWholeName()
    {
        const NameMatcher pdf(QStringLiteral("*.pdf"));
        QVERIFY(pdf.hasWildcards());
        QVERIFY(pdf.matches(QStringLiteral("Report.PDF")));
        QVERIFY(pdf.matches(QStringLiteral(".pdf")));
        QVERIFY(!pdf.matches(QStringLiteral("Report.pdf.txt")));
        const NameMatcher year(QStringLiteral("звіт_202?"));
        QVERIFY(year.matches(QStringLiteral("Звіт_2025")));
        QVERIFY(!year.matches(QStringLiteral("звіт_20255")));
        QVERIFY(!year.matches(QStringLiteral("звіт_202")));
        QVERIFY(!year.matches(QStringLiteral("мій звіт_2025"))); // the whole name
        QVERIFY(NameMatcher(QStringLiteral("*")).matches(QStringLiteral("x.y")));
        QVERIFY(NameMatcher(QStringLiteral("a*b*c")).matches(QStringLiteral("aXXbYYc")));
        QVERIFY(!NameMatcher(QStringLiteral("a*b*c")).matches(QStringLiteral("aXXcYYb")));
    }

    void matchesTheExtensionToo()
    {
        QVERIFY(NameMatcher(QStringLiteral("pdf")).matches(QStringLiteral("report.pdf")));
        QVERIFY(NameMatcher(QStringLiteral("t.p")).matches(QStringLiteral("report.pdf"))); // across the dot
        QVERIFY(NameMatcher(QStringLiteral("rt.pdf")).matches(QStringLiteral("report.pdf")));
    }

    void tellsTheMatchedPart()
    {
        const auto part = NameMatcher(QStringLiteral("ПОРТ")).matchedPart(QStringLiteral("Звіт порт.txt"));
        QVERIFY(part);
        QCOMPARE(part->start, 5);
        QCOMPARE(part->length, 4);
        QVERIFY(!NameMatcher(QStringLiteral("*.txt")).matchedPart(QStringLiteral("a.txt"))); // not with wildcards
        QVERIFY(!NameMatcher(QStringLiteral("zz")).matchedPart(QStringLiteral("a.txt")));
    }

    // --- The name filter of the list.

    void filterNarrowsTheRows()
    {
        FileListModel model;
        model.setListing(prepareListing({item(QStringLiteral("alpha.txt")), item(QStringLiteral("beta.txt")),
                                         item(QStringLiteral("Gamma.doc")), item(QStringLiteral(".ALPHA"), true)},
                                        QLocale(QLocale::English)));
        QCOMPARE(model.rowCount(), 3); // the hidden one is not shown
        model.setNameFilter(NameMatcher(QStringLiteral("ALPHA")));
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.itemAt(0).name, QStringLiteral("alpha.txt"));
        QCOMPARE(model.filteredOutCount(), 2); // "Showing 1 of 3": the hidden one counts as hidden
        model.setNameFilter(NameMatcher(QStringLiteral("*.txt")));
        QCOMPARE(model.rowCount(), 2);
        model.setShowHidden(true);
        model.setNameFilter(NameMatcher(QStringLiteral("alpha")));
        QCOMPARE(model.rowCount(), 2);
        model.setNameFilter({});
        QCOMPARE(model.rowCount(), 4);
        QCOMPARE(model.filteredOutCount(), 0);
    }

    void filteredOutItemsAreNotSelected()
    {
        FileListModel model;
        model.setListing(prepareListing({item(QStringLiteral("a1")), item(QStringLiteral("b1"))}, QLocale(QLocale::English)));
        model.selectAllRows();
        QCOMPARE(model.selection().items, 2);
        model.setNameFilter(NameMatcher(QStringLiteral("a")));
        QCOMPARE(model.selection().items, 1); // nobody deletes what he does not see
        QCOMPARE(model.namesToActOn(), QStringList{QStringLiteral("a1")});
    }

    // --- The walk.

    void findsInNestedFolders()
    {
        QVERIFY(writeFile(m_root + QStringLiteral("/Report top.txt")));
        QVERIFY(writeFile(m_root + QStringLiteral("/Reports/2025/report Q1.pdf")));
        QVERIFY(writeFile(m_root + QStringLiteral("/Reports/2025/other.pdf")));
        QVERIFY(writeFile(m_root + QStringLiteral("/a/b/c/d/deep REPORT.doc")));
        const QList<FolderItem> found = searchAll(m_root, QStringLiteral("report"));
        QCOMPARE(pathsOf(found), (QStringList{QStringLiteral("Report top.txt"), QStringLiteral("Reports"),
                                              QStringLiteral("Reports/2025/report Q1.pdf"),
                                              QStringLiteral("a/b/c/d/deep REPORT.doc")}));
        // The folder of each result, relative to the folder searched.
        for (const FolderItem &result : found) {
            if (result.name == QLatin1String("report Q1.pdf"))
                QCOMPARE(result.folder, QStringLiteral("Reports/2025"));
            if (result.name == QLatin1String("Report top.txt"))
                QCOMPARE(result.folder, QString());
            if (result.name == QLatin1String("Reports"))
                QVERIFY(result.isFolder);
        }
    }

    void countsTheFoldersLookedThrough()
    {
        QVERIFY(QDir().mkpath(m_root + QStringLiteral("/a/b")));
        QVERIFY(QDir().mkpath(m_root + QStringLiteral("/c")));
        SubfolderSearch search;
        searchAll(m_root, QStringLiteral("zzz"), false, &search);
        QCOMPARE(search.foldersRead(), 4); // root, a, a/b, c
        QCOMPARE(search.foundCount(), 0);
        QCOMPARE(search.unreadable(), 0);
    }

    void doesNotFollowAFolderLink()
    {
        QVERIFY(writeFile(m_root + QStringLiteral("/a/x.txt")));
        // A link inside "a" back to the root: following it would loop.
        if (!duo::tests::makeFolderAlias(m_root, m_root + QStringLiteral("/a/loop x")))
            QSKIP("could not make a folder link here");
        SubfolderSearch search;
        const QList<FolderItem> found = searchAll(m_root, QStringLiteral("x"), false, &search);
        // The file once, and the link itself (its name matches), never what is behind it.
        QCOMPARE(pathsOf(found), (QStringList{QStringLiteral("a/loop x"), QStringLiteral("a/x.txt")}));
        QCOMPARE(search.foldersRead(), 2);
    }

    void doesNotWalkIntoAnotherDevice()
    {
        // A fake second device: "mounted" and what is in it are on device 2, the rest on 1.
        QVERIFY(writeFile(m_root + QStringLiteral("/mounted/inside match.txt")));
        QVERIFY(writeFile(m_root + QStringLiteral("/plain/match here.txt")));
        SubfolderSearch search;
        search.setDeviceId([](const QString &path) -> std::optional<quint64> {
            return path.contains(QLatin1String("mounted")) ? 2 : 1;
        });
        const QList<FolderItem> found = searchAll(m_root, QStringLiteral("m"), false, &search);
        QCOMPARE(pathsOf(found), (QStringList{QStringLiteral("mounted"), QStringLiteral("plain/match here.txt")}));
        QCOMPARE(search.foldersRead(), 2); // root and plain: "mounted" is listed, not entered
    }

    void doesNotWalkIntoARealMountOnLinux()
    {
        if (!duo::tests::isLinux())
            QSKIP("/dev/pts as a second file system inside /dev is a Linux thing");
        if (!QFileInfo::exists(QStringLiteral("/dev/pts/ptmx")) || !QFileInfo::exists(QStringLiteral("/dev/ptmx")))
            QSKIP("this system has no /dev/ptmx and /dev/pts/ptmx");
        if (platform::folderDeviceId(QStringLiteral("/dev")) == platform::folderDeviceId(QStringLiteral("/dev/pts")))
            QSKIP("/dev/pts is not mounted as its own file system here");
        const QList<FolderItem> found = searchAll(QStringLiteral("/dev"), QStringLiteral("ptmx"), true);
        const QStringList paths = pathsOf(found);
        QVERIFY2(paths.contains(QStringLiteral("ptmx")), qPrintable(paths.join(QLatin1Char(','))));
        QVERIFY2(!paths.contains(QStringLiteral("pts/ptmx")), qPrintable(paths.join(QLatin1Char(','))));
    }

    void skipsAndCountsAnUnreadableFolder()
    {
        QVERIFY(writeFile(m_root + QStringLiteral("/open/found.txt")));
        QVERIFY(writeFile(m_root + QStringLiteral("/locked/found too.txt")));
        m_locked = m_root + QStringLiteral("/locked");
        bool locked = false;
        if (duo::tests::isWindows()) {
            locked = QProcess::execute(QStringLiteral("icacls"), {QDir::toNativeSeparators(m_locked), QStringLiteral("/deny"),
                                                                 QStringLiteral("*S-1-1-0:(RD)")})
                     == 0;
        } else {
            locked = QFile::setPermissions(m_locked, QFileDevice::WriteOwner);
        }
        if (!locked || QDir(m_locked).entryList(QDir::Files).contains(QStringLiteral("found too.txt")))
            QSKIP("the folder stays readable for this user (an administrator or root)");
        SubfolderSearch search;
        const QList<FolderItem> found = searchAll(m_root, QStringLiteral("found"), false, &search);
        QCOMPARE(pathsOf(found), QStringList{QStringLiteral("open/found.txt")});
        QCOMPARE(search.unreadable(), 1);
    }

    void hiddenItemsFollowTheSetting()
    {
        QString hiddenFile = m_root + QStringLiteral("/shown/hid note.txt");
        QString hiddenFolder = m_root + QStringLiteral("/hid folder");
        if (!duo::tests::isWindows()) {
            hiddenFile = m_root + QStringLiteral("/shown/.hid note.txt");
            hiddenFolder = m_root + QStringLiteral("/.hid folder");
        }
        QVERIFY(writeFile(hiddenFile));
        QVERIFY(writeFile(hiddenFolder + QStringLiteral("/inside note.txt")));
        QVERIFY(writeFile(m_root + QStringLiteral("/shown/plain note.txt")));
        if (duo::tests::isWindows()) {
            QVERIFY(hideOnWindows(hiddenFile));
            QVERIFY(hideOnWindows(hiddenFolder));
        }
        QCOMPARE(pathsOf(searchAll(m_root, QStringLiteral("note"))), QStringList{QStringLiteral("shown/plain note.txt")});
        const QStringList all = pathsOf(searchAll(m_root, QStringLiteral("note"), true));
        QCOMPARE(all.size(), 3); // the hidden file, and the file in the hidden folder too
    }

    void stopsWithin100Ms()
    {
        // Enough folders that the walk is still running when it is stopped.
        constexpr int kFolders = 3000;
        for (int i = 0; i < kFolders; ++i)
            QVERIFY(QDir().mkpath(m_root + QStringLiteral("/f%1/g").arg(i)));
        SubfolderSearch search;
        search.start(m_root, NameMatcher(QStringLiteral("nothing like this")), false);
        QTest::qWait(10);
        const qint64 before = search.foldersRead();
        QElapsedTimer clock;
        clock.start();
        search.stop();
        QVERIFY(search.waitForWorker(1000));
        const qint64 elapsed = clock.elapsed();
        qInfo("stopped after %lld of %d folders, the worker ended in %lld ms", before, 2 * kFolders + 1, elapsed);
        if (before >= 2 * kFolders + 1)
            QSKIP("the walk had already ended before the stop");
        QVERIFY2(elapsed < 100, qPrintable(QString::number(elapsed)));
        QVERIFY(search.foldersRead() < 2 * kFolders + 1);
        QVERIFY(!search.isRunning());
    }

    void restartGivesOnlyTheNewResults()
    {
        for (int i = 0; i < 200; ++i) {
            QVERIFY(writeFile(m_root + QStringLiteral("/d%1/apple %1.txt").arg(i)));
            QVERIFY(writeFile(m_root + QStringLiteral("/d%1/berry %1.txt").arg(i)));
        }
        SubfolderSearch search;
        QSignalSpy finished(&search, &SubfolderSearch::finished);
        search.start(m_root, NameMatcher(QStringLiteral("apple")), false);
        QTest::qWait(5);
        search.start(m_root, NameMatcher(QStringLiteral("berry")), false);
        QVERIFY(finished.wait(kWaitMs));
        QCOMPARE(finished.size(), 1); // the first walk reports nothing any more
        const QList<FolderItem> found = search.takeFound();
        QCOMPARE(found.size(), 200);
        for (const FolderItem &result : found)
            QVERIFY2(result.name.startsWith(QLatin1String("berry")), qPrintable(result.name));
    }

    // --- The search of a pane.

    void tickStaysWhenGoingToAnotherFolder()
    {
        QVERIFY(writeFile(m_root + QStringLiteral("/a/inner/match one.txt")));
        QVERIFY(writeFile(m_root + QStringLiteral("/b/match two.txt")));
        Pane pane(m_root);
        pane.list.setSearchInSubfolders(true);
        pane.list.setSearchText(QStringLiteral("match"));
        QVERIFY(pane.list.showsResults());
        QVERIFY(QTest::qWaitFor([&] { return pane.list.searchState() == PaneList::SearchState::Done; }, kWaitMs));
        QVERIFY(QTest::qWaitFor([&] { return pane.list.model()->rowCount() == 2; }, kWaitMs));
        QCOMPARE(rowPaths(*pane.list.model()),
                 (QStringList{QStringLiteral("a/inner/match one.txt"), QStringLiteral("b/match two.txt")}));
        QCOMPARE(pane.list.searchedFolders(), 4);

        pane.state.navigateActiveTab(PaneSide::Left, FolderTarget{m_root + QStringLiteral("/a")});
        QVERIFY(pane.list.searchText().isEmpty()); // the field is cleared
        QVERIFY(pane.list.searchInSubfolders());   // the tick stays
        QVERIFY(!pane.list.showsResults());
        QVERIFY(QTest::qWaitFor([&] { return pane.ready(); }, kWaitMs));
        QCOMPARE(rowPaths(*pane.list.model()), QStringList{QStringLiteral("inner")});
        // Typing again in the other folder searches there.
        pane.list.setSearchText(QStringLiteral("match"));
        QVERIFY(QTest::qWaitFor([&] { return pane.list.searchState() == PaneList::SearchState::Done; }, kWaitMs));
        QVERIFY(QTest::qWaitFor([&] { return pane.list.model()->rowCount() == 1; }, kWaitMs));
        QCOMPARE(rowPaths(*pane.list.model()), QStringList{QStringLiteral("inner/match one.txt")});
    }

    void untickShowsTheFolder()
    {
        QVERIFY(writeFile(m_root + QStringLiteral("/sub/needle.txt")));
        QVERIFY(writeFile(m_root + QStringLiteral("/needle here.txt")));
        QVERIFY(writeFile(m_root + QStringLiteral("/other.txt")));
        Pane pane(m_root);
        pane.list.setSearchText(QStringLiteral("needle"));
        QVERIFY(!pane.list.showsResults()); // the filter of the folder
        QCOMPARE(rowPaths(*pane.list.model()), QStringList{QStringLiteral("needle here.txt")});
        QCOMPARE(pane.list.model()->filteredOutCount(), 2);
        QVERIFY(!pane.list.isColumnVisible(FileListColumn::Folder));

        pane.list.setSearchInSubfolders(true);
        QVERIFY(pane.list.showsResults());
        QVERIFY(pane.list.isColumnVisible(FileListColumn::Folder)); // only with results
        QCOMPARE(fileListColumnPosition(pane.list.columns(), FileListColumn::Folder), 1); // right after Name
        QVERIFY(QTest::qWaitFor([&] { return pane.list.model()->rowCount() == 2; }, kWaitMs));

        pane.list.setSearchInSubfolders(false);
        QVERIFY(!pane.list.showsResults());
        QVERIFY(!pane.list.isColumnVisible(FileListColumn::Folder));
        QVERIFY(QTest::qWaitFor([&] { return pane.ready(); }, kWaitMs));
        QCOMPARE(rowPaths(*pane.list.model()), QStringList{QStringLiteral("needle here.txt")}); // the filter stays
        pane.list.setSearchText({});
        QCOMPARE(rowPaths(*pane.list.model()),
                 (QStringList{QStringLiteral("needle here.txt"), QStringLiteral("other.txt"), QStringLiteral("sub")}));
    }

    void clearingTheTextShowsTheFolder()
    {
        QVERIFY(writeFile(m_root + QStringLiteral("/sub/needle.txt")));
        Pane pane(m_root);
        pane.list.setSearchInSubfolders(true);
        pane.list.setSearchText(QStringLiteral("needle"));
        QVERIFY(QTest::qWaitFor([&] { return pane.list.model()->rowCount() == 1; }, kWaitMs));
        pane.list.setSearchText({});
        QVERIFY(!pane.list.showsResults());
        QVERIFY(QTest::qWaitFor([&] { return pane.ready() && pane.list.model()->rowCount() == 1; }, kWaitMs));
        QCOMPARE(rowPaths(*pane.list.model()), QStringList{QStringLiteral("sub")});
    }

    void stopKeepsWhatWasFound()
    {
        for (int i = 0; i < 2000; ++i)
            QVERIFY(QDir().mkpath(m_root + QStringLiteral("/f%1/g").arg(i)));
        QVERIFY(writeFile(m_root + QStringLiteral("/f0/hit.txt")));
        Pane pane(m_root);
        pane.list.setSearchInSubfolders(true);
        pane.list.setSearchText(QStringLiteral("hit"));
        QVERIFY(pane.list.canStop());
        pane.list.stop();
        QCOMPARE(pane.list.searchState(), PaneList::SearchState::Stopped);
        QVERIFY(!pane.list.canStop());
        QVERIFY(pane.list.showsResults()); // the results stay, the folder is not shown
        // ↻ searches again.
        pane.list.refresh();
        QCOMPARE(pane.list.searchState(), PaneList::SearchState::Running);
        QVERIFY(QTest::qWaitFor([&] { return pane.list.searchState() == PaneList::SearchState::Done; }, kWaitMs));
        QVERIFY(QTest::qWaitFor([&] { return pane.list.model()->rowCount() == 1; }, kWaitMs));
    }

    void resultsOfADeletedItemLoseTheirRow()
    {
        QVERIFY(writeFile(m_root + QStringLiteral("/x/gone.txt")));
        QVERIFY(writeFile(m_root + QStringLiteral("/y/gone stays.txt")));
        Pane pane(m_root);
        pane.list.setSearchInSubfolders(true);
        pane.list.setSearchText(QStringLiteral("gone"));
        QVERIFY(QTest::qWaitFor([&] { return pane.list.model()->rowCount() == 2; }, kWaitMs));
        QVERIFY(QFile::remove(m_root + QStringLiteral("/x/gone.txt")));
        pane.list.resultsMayHaveChanged(); // as after a task of the queue
        QVERIFY(QTest::qWaitFor([&] { return pane.list.model()->rowCount() == 1; }, kWaitMs));
        QCOMPARE(rowPaths(*pane.list.model()), QStringList{QStringLiteral("y/gone stays.txt")});
        // A rename that DUO did: the row follows.
        QVERIFY(QFile::rename(m_root + QStringLiteral("/y/gone stays.txt"), m_root + QStringLiteral("/y/gone moved.txt")));
        pane.list.resultRenamed(m_root + QStringLiteral("/y/gone stays.txt"), m_root + QStringLiteral("/y/gone moved.txt"));
        QVERIFY(QTest::qWaitFor([&] { return rowPaths(*pane.list.model()) == QStringList{QStringLiteral("y/gone moved.txt")}; },
                                kWaitMs));
    }

    void resultsStayWithTheirTab()
    {
        for (int i = 0; i < 30; ++i)
            QVERIFY(writeFile(m_root + QStringLiteral("/d%1/found %1.txt").arg(i)));
        const QString other = QDir(m_dir->path()).filePath(QStringLiteral("other"));
        QVERIFY(writeFile(other + QStringLiteral("/x.txt")));
        Pane pane(m_root, other);
        pane.list.setSearchInSubfolders(true);
        pane.list.setSearchText(QStringLiteral("found"));
        QVERIFY(QTest::qWaitFor([&] { return pane.list.searchState() == PaneList::SearchState::Done; }, kWaitMs));
        QVERIFY(QTest::qWaitFor([&] { return pane.list.model()->rowCount() == 30; }, kWaitMs));
        FileListModel &model = *pane.list.model();
        model.selectRow(3, FileListModel::SelectMode::Only);
        model.selectRow(7, FileListModel::SelectMode::Toggle);
        const QString focused = model.itemAt(model.focusedRow()).relativePath();
        pane.list.setScrollOffset(120);
        const int walks = pane.list.searchesStarted();
        const int reads = pane.list.readsStarted();

        pane.state.setActiveTabIndex(PaneSide::Left, 1);
        QVERIFY(!pane.list.showsResults());
        QVERIFY(QTest::qWaitFor([&] { return pane.ready() && model.rowCount() == 1; }, kWaitMs));
        pane.state.setActiveTabIndex(PaneSide::Left, 0);

        QCOMPARE(pane.list.searchesStarted(), walks); // no new walk
        QVERIFY(pane.list.showsResults());
        QCOMPARE(pane.list.searchState(), PaneList::SearchState::Done);
        QCOMPARE(model.rowCount(), 30); // at once
        QCOMPARE(model.selection().items, 2);
        QCOMPARE(model.itemAt(model.focusedRow()).relativePath(), focused);
        QCOMPARE(pane.list.takeScrollToRestore(), std::optional<int>(120));
        QVERIFY(pane.list.isColumnVisible(FileListColumn::Folder));
        QCOMPARE(pane.list.readsStarted(), reads + 1); // only the other tab's folder was read
        QTest::qWait(200);
        QCOMPARE(pane.list.searchesStarted(), walks);
        QCOMPARE(model.rowCount(), 30);
        // Refresh searches again.
        pane.list.refresh();
        QCOMPARE(pane.list.searchesStarted(), walks + 1);
    }

    void runningSearchGoesOnWhileItsTabIsNotShown()
    {
        for (int i = 0; i < 3000; ++i)
            QVERIFY(QDir().mkpath(m_root + QStringLiteral("/f%1/g").arg(i)));
        QVERIFY(writeFile(m_root + QStringLiteral("/f2999/g/needle.txt")));
        const QString other = QDir(m_dir->path()).filePath(QStringLiteral("other"));
        QVERIFY(QDir().mkpath(other));
        Pane pane(m_root, other);
        pane.list.setSearchInSubfolders(true);
        pane.list.setSearchText(QStringLiteral("needle"));
        QVERIFY(QTest::qWaitFor([&] { return pane.list.searchesStarted() == 1; }, kWaitMs));
        QCOMPARE(pane.list.searchState(), PaneList::SearchState::Running);
        pane.state.setActiveTabIndex(PaneSide::Left, 1);
        QVERIFY(!pane.list.showsResults());
        QVERIFY(QTest::qWaitFor([&] { return pane.ready(); }, kWaitMs));
        QTest::qWait(300);
        pane.state.setActiveTabIndex(PaneSide::Left, 0);
        QVERIFY(pane.list.showsResults());
        QCOMPARE(pane.list.searchesStarted(), 1); // the same walk
        QVERIFY(QTest::qWaitFor([&] { return pane.list.searchState() == PaneList::SearchState::Done; }, kWaitMs));
        QVERIFY(QTest::qWaitFor([&] { return pane.list.model()->rowCount() == 1; }, kWaitMs));
        QCOMPARE(rowPaths(*pane.list.model()), QStringList{QStringLiteral("f2999/g/needle.txt")});
        QCOMPARE(pane.list.searchedFolders(), 6001);
    }

private:
    // One pane (the left) on `folder`, as DUO puts it together.
    struct Pane
    {
        explicit Pane(const QString &folder, const QString &secondTab = {})
            : state(workspaceWith(folder, secondTab))
            , registry(FolderSourceRegistry::withBuiltInProviders())
            , list(state, PaneSide::Left, settings, registry)
        {
            QVERIFY(QTest::qWaitFor([this] { return ready(); }, kWaitMs));
        }
        bool ready() const { return list.status() == PaneList::Status::Ready; }

        WindowLayoutState state;
        ListSettings settings;
        FolderSourceRegistry registry;
        PaneList list;
    };

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_root;
    QString m_locked;
};

QTEST_GUILESS_MAIN(TestSearch)

#include "tst_search.moc"
