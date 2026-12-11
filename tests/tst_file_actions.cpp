// Task 022: delete to the Trash and for good, rename, new folder. Task 027: new file.

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

#include <atomic>
#include <functional>
#include <memory>
#include <utility>

#include "duo/core/actions/file_actions.h"
#include "duo/core/platform/file_templates.h"
#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/targets/target_comparer.h"
#include "duo/core/transfers/transfer_queue.h"
#include "duo/core/tree/pane_tree.h"
#include "test_support.h"

using namespace duo::core;
using namespace duo::tests;
using duo::core::platform::LocalTransferFileSystem;
using duo::core::platform::NameRules;
using duo::core::platform::SystemErrorCause;

namespace {

constexpr int kWaitMs = 20000;

// The local disks with a fake Trash (a folder on the same disk) and a gate for deletions.
class FakeFileSystem : public LocalTransferFileSystem
{
public:
    bool hasTrash(const QString &) override { return trash.load(); }
    bool moveToTrash(const QString &path, QString *detail, QString *where) override
    {
        wait();
        const QString to = QDir(trashFolder).filePath(
            QStringLiteral("%1-%2").arg(trashed.fetch_add(1)).arg(QFileInfo(path).fileName()));
        if (!LocalTransferFileSystem::rename(path, to, nullptr)) {
            *detail = QStringLiteral("the Trash did not take it"); // the shell gives no reason
            return false;
        }
        if (where)
            *where = to;
        return true;
    }
    bool removeFile(const QString &path, QString *detail) override
    {
        wait();
        return LocalTransferFileSystem::removeFile(path, detail);
    }
    bool rename(const QString &from, const QString &to, QString *detail) override
    {
        if (beforeRename)
            std::exchange(beforeRename, {})(to);
        return LocalTransferFileSystem::rename(from, to, detail);
    }
    void wait()
    {
        const int call = ++calls;
        while (gate.load() && call > allowed.load())
            QThread::msleep(5);
    }

    std::function<void(const QString &to)> beforeRename; // once
    QString trashFolder;
    std::atomic<bool> trash = true;
    std::atomic<int> trashed = 0;
    std::atomic<int> calls = 0;
    // While `gate` is on, only the first `allowed` deletions go through.
    std::atomic<bool> gate = false;
    std::atomic<int> allowed = 0;
};

bool writeFile(const QString &path, const QByteArray &data = "x")
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

// A broken link is there too.
bool isThere(const QString &path)
{
    const QFileInfo info(path);
    return info.exists() || info.isSymbolicLink() || info.isJunction();
}

// The name as the folder lists it (letter case counts).
bool listed(const QString &folder, const QString &name)
{
    return QDir(folder)
        .entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)
        .contains(name);
}

// While it lives, nothing can be created in `folder` (Linux, macOS: nor removed from it).
class ReadOnlyFolder
{
public:
    explicit ReadOnlyFolder(const QString &folder) : m_folder(folder)
    {
        if (isWindows())
            ok = icacls({QStringLiteral("/deny"), QStringLiteral("*S-1-1-0:(AD,WD)")});
        else
            ok = QFile::setPermissions(folder, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
        QFile probe(QDir(folder).filePath(QStringLiteral("probe")));
        if (probe.open(QIODevice::WriteOnly)) { // root may write everywhere
            probe.remove();
            ok = false;
        }
    }
    ~ReadOnlyFolder()
    {
        if (isWindows())
            icacls({QStringLiteral("/remove:d"), QStringLiteral("*S-1-1-0")});
        else
            QFile::setPermissions(m_folder, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                                | QFileDevice::ExeOwner);
    }
    bool ok = false;

private:
    bool icacls(const QStringList &arguments)
    {
        QProcess process;
        process.start(QStringLiteral("icacls"),
                      QStringList{QDir::toNativeSeparators(m_folder)} + arguments);
        return process.waitForFinished(10000) && process.exitCode() == 0;
    }
    QString m_folder;
};

Workspace workspaceWith(const QString &leftPath, const QString &rightPath)
{
    const auto pane = [](const QString &path) {
        TabSet set;
        set.tabs.emplace_back(FolderTarget{path});
        PaneState state;
        state.tabSets.push_back(std::move(set));
        return state;
    };
    Workspace workspace;
    workspace.left = pane(leftPath);
    workspace.right = pane(rightPath);
    return workspace;
}

QStringList namesOf(const FileListModel &model)
{
    QStringList names;
    for (int row = 0; row < model.rowCount(); ++row)
        names << model.itemAt(row).name;
    return names;
}

QString focusedName(const FileListModel &model)
{
    const int row = model.focusedRow();
    return row < 0 ? QString() : model.itemAt(row).name;
}

} // namespace

class TestFileActions : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        // Without links above it (macOS /var), so paths compare as written.
        const QString root = QFileInfo(m_dir->path()).canonicalFilePath();
        m_work = root + QStringLiteral("/work");
        QVERIFY(QDir().mkpath(m_work));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/trash")));
        m_fs = std::make_shared<FakeFileSystem>();
        m_fs->trashFolder = root + QStringLiteral("/trash");
        m_queue = std::make_unique<TransferQueue>(m_fs);
        m_state = std::make_unique<WindowLayoutState>(workspaceWith(m_work, m_work));
        m_actions = std::make_unique<FileActions>(m_fs, *m_queue, *m_state);
        m_actions->setFileTemplates(platform::createFolderTemplates({})); // no template: empty files
    }
    void cleanup()
    {
        m_fs->gate = false;
        m_actions.reset();
        m_queue.reset();
        m_state.reset();
        // QTemporaryDir leaves broken links behind on Windows.
        QStringList links;
        QDirIterator it(m_dir->path(), QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            if (it.nextFileInfo().isSymbolicLink())
                links << it.filePath();
        }
        for (const QString &link : std::as_const(links))
            m_fs->removeFile(link, nullptr);
        m_dir.reset();
    }

    // --- Delete

    void deletes_data()
    {
        QTest::addColumn<bool>("forGood");
        QTest::newRow("to the Trash") << false;
        QTest::newRow("for good") << true;
    }
    // Files, a read-only file, a folder with things inside, links: the link goes, its target
    // stays, also for a link inside a deleted folder.
    void deletes()
    {
        QFETCH(bool, forGood);
        const QString outside = QFileInfo(m_work).absolutePath() + QStringLiteral("/outside");
        QVERIFY(writeFile(outside + QStringLiteral("/kept.txt")));
        QVERIFY(writeFile(at("a.txt")));
        QVERIFY(writeFile(at("locked.txt")));
        QVERIFY(QFile::setPermissions(at("locked.txt"), QFileDevice::ReadOwner));
        QVERIFY(writeFile(at("folder/deep/b.txt")));
        QVERIFY(writeFile(at("folder/locked.txt")));
        QVERIFY(QFile::setPermissions(at("folder/locked.txt"), QFileDevice::ReadOwner));
        QVERIFY(makeFolderAlias(outside, at("link")));
        QVERIFY(makeFolderAlias(outside, at("folder/inner link")));
        QVERIFY(writeFile(at("stays.txt")));

        const DeleteRequest request =
            m_actions->prepareDelete(m_work, {"a.txt", "locked.txt", "folder", "link"}, forGood);
        QCOMPARE(request.paths.size(), 4);
        QCOMPARE(request.files, 3);
        QCOMPARE(request.folders, 1);
        QCOMPARE(request.ask, forGood); // to the Trash: no question
        const TransferTaskInfo task = run(m_actions->startDelete(request));
        QCOMPARE(task.state, TransferState::Done);
        QCOMPARE(task.kind, TransferKind::Delete);
        QVERIFY2(task.failures.isEmpty(), qPrintable(task.failures.value(0).detail));
        QCOMPARE(task.totalObjects, 4);
        QCOMPARE(task.group(ResultGroup::Done).files, 3);
        QCOMPARE(task.group(ResultGroup::Done).folders, 1);
        QCOMPARE(task.doneFiles, task.totalFiles);
        for (const char *name : {"a.txt", "locked.txt", "folder", "link"})
            QVERIFY2(!isThere(at(name)), name);
        QVERIFY(isThere(at("stays.txt")));
        QVERIFY(QFile::exists(outside + QStringLiteral("/kept.txt")));

        // The record for undo: where each one was and is.
        QCOMPARE(m_fs->trashed.load(), forGood ? 0 : 4);
        QCOMPARE(steps().size(), forGood ? 0 : 1); // for good: nothing to undo
        if (forGood)
            return;
        const ActionStep step = steps().first();
        QCOMPARE(step.kind, ActionKind::Delete);
        QCOMPARE(step.objects.size(), 4);
        QCOMPARE(step.objects[2].path, at("folder"));
        QCOMPARE(step.objects[2].folders, 1);
        for (const DoneObject &object : step.objects)
            QVERIFY(isThere(object.trashed));
    }

    void brokenLinkIsDeleted()
    {
        for (const bool forGood : {false, true}) {
            if (!makeSymbolicLink(at("nowhere"), at("broken")))
                QSKIP("this system does not let the test create a symbolic link");
            const TransferTaskInfo task = run(m_queue->addDelete({at("broken")}, forGood));
            QVERIFY(task.failures.isEmpty());
            QVERIFY(!isThere(at("broken")));
        }
    }

    void inUse_data() { deletes_data(); }
    // Windows: a file open in another program stays, with that reason, and the rest goes on.
    // Inside a folder: that file is named. Closed and tried again: it goes.
    void inUse()
    {
        if (!isWindows())
            QSKIP("only Windows refuses to delete an open file");
        QFETCH(bool, forGood);
        QVERIFY(writeFile(at("1.txt")));
        QVERIFY(writeFile(at("2.txt")));
        QVERIFY(writeFile(at("3.txt")));
        QVERIFY(writeFile(at("folder/other.txt")));
        QVERIFY(writeFile(at("folder/deep/open.txt")));
        QFile first(at("2.txt")); // Qt opens files without sharing the delete
        QFile second(at("folder/deep/open.txt"));
        QVERIFY(first.open(QIODevice::ReadOnly));
        QVERIFY(second.open(QIODevice::ReadOnly));

        const quint64 id =
            m_queue->addDelete({at("1.txt"), at("2.txt"), at("folder"), at("3.txt")}, forGood);
        TransferTaskInfo task = run(id);
        QCOMPARE(task.state, TransferState::Done);
        QCOMPARE(task.failures.size(), 2);
        QCOMPARE(task.failures[0].item.source, at("2.txt"));
        QCOMPARE(task.failures[0].object(), at("2.txt"));
        QCOMPARE(task.failures[0].kind,
                 forGood ? TransferErrorKind::CannotDelete : TransferErrorKind::CannotTrash);
        QCOMPARE(task.failures[0].cause, SystemErrorCause::InUse);
        QCOMPARE(task.failures[1].item.source, at("folder"));
        QCOMPARE(task.failures[1].object(), at("folder/deep/open.txt"));
        QCOMPARE(task.failures[1].cause, SystemErrorCause::InUse);
        QCOMPARE(task.group(ResultGroup::Done).files, 2);
        QCOMPARE(task.group(ResultGroup::Failed).files, 1);
        QCOMPARE(task.group(ResultGroup::Failed).folders, 1);
        QVERIFY(!isThere(at("1.txt")) && !isThere(at("3.txt")));
        QVERIFY(isThere(at("2.txt")) && isThere(at("folder/deep/open.txt")));
        QCOMPARE(isThere(at("folder/other.txt")), !forGood); // the Trash takes it whole or not
        if (!forGood)
            QCOMPARE(steps().last().objects.size(), 2);

        first.close();
        second.close();
        QVERIFY(task.canRetry());
        m_queue->retryFailed(id);
        task = run(id);
        QVERIFY(task.failures.isEmpty());
        QVERIFY(!isThere(at("2.txt")) && !isThere(at("folder")));
        QCOMPARE(steps().size(), forGood ? 0 : 2);
        if (!forGood)
            QCOMPARE(steps().last().objects.size(), 2);
    }

    // Linux, macOS: nothing can be removed from a read-only folder.
    void noAccess()
    {
        if (isWindows())
            QSKIP("folder permissions of Linux and macOS");
        QVERIFY(writeFile(at("folder/a.txt")));
        QVERIFY(writeFile(at("b.txt")));
        const ReadOnlyFolder readOnly(at("folder"));
        if (!readOnly.ok)
            QSKIP("the test runs as root: nothing is read-only");
        const TransferTaskInfo task = run(m_queue->addDelete({at("folder"), at("b.txt")}, true));
        QCOMPARE(task.failures.size(), 1);
        QCOMPARE(task.failures[0].object(), at("folder/a.txt"));
        QCOMPARE(task.failures[0].cause, SystemErrorCause::NoAccess);
        QVERIFY(isThere(at("folder/a.txt")));
        QVERIFY(!isThere(at("b.txt")));
    }

    void missingSource()
    {
        QVERIFY(writeFile(at("a.txt")));
        const TransferTaskInfo task = run(m_queue->addDelete({at("gone.txt"), at("a.txt")}, false));
        QCOMPARE(task.failures.size(), 1);
        QCOMPARE(task.failures[0].kind, TransferErrorKind::SourceMissing);
        QVERIFY(!task.canRetry());
        QVERIFY(!isThere(at("a.txt")));
    }

    void cancelInTheMiddle_data() { deletes_data(); }
    void cancelInTheMiddle()
    {
        QFETCH(bool, forGood);
        QStringList paths;
        for (const char *name : {"0.txt", "1.txt", "2.txt", "3.txt", "4.txt"}) {
            paths << at(name);
            QVERIFY(writeFile(paths.last()));
        }
        m_fs->allowed = 2;
        m_fs->gate = true;
        const quint64 id = m_queue->addDelete(paths, forGood);
        QTRY_COMPARE_WITH_TIMEOUT(m_fs->calls.load(), 3, kWaitMs); // the third is on its way
        QTRY_COMPARE_WITH_TIMEOUT(m_queue->task(id)->doneFiles, 2, kWaitMs);
        m_queue->cancel(id);
        m_fs->gate = false;
        const TransferTaskInfo task = run(id);
        QCOMPARE(task.state, TransferState::Cancelled);
        QVERIFY(task.failures.isEmpty());
        QCOMPARE(task.group(ResultGroup::Done).files, 3);
        QCOMPARE(task.group(ResultGroup::Cancelled).files, 2);
        QVERIFY(!isThere(paths[0]) && !isThere(paths[1]) && !isThere(paths[2]));
        QVERIFY(isThere(paths[3]) && isThere(paths[4]));
        // What went is kept for undo.
        QCOMPARE(steps().size(), forGood ? 0 : 1);
        if (!forGood)
            QCOMPARE(steps().first().objects.size(), 3);
    }

    // No Trash on the disk: a question, and nothing is deleted before the answer.
    void noTrashAsks()
    {
        QVERIFY(writeFile(at("a.txt")));
        QVERIFY(writeFile(at("folder/b.txt")));
        m_fs->trash = false;
        const DeleteRequest request = m_actions->prepareDelete(m_work, {"a.txt", "folder"}, false);
        QVERIFY(request.ask);
        QVERIFY(request.forGood);
        QVERIFY(!request.hasTrash);
        QVERIFY(m_queue->tasks().isEmpty());
        QTest::qWait(150);
        QVERIFY(isThere(at("a.txt")) && isThere(at("folder/b.txt")));

        // "Delete for good", with "do not ask again": only this question stops.
        QSignalSpy asks(m_actions.get(), &FileActions::asksChanged);
        const TransferTaskInfo task = run(m_actions->startDelete(request, true));
        QVERIFY(task.forGood);
        QVERIFY(!isThere(at("a.txt")) && !isThere(at("folder")));
        QCOMPARE(asks.size(), 1);
        QVERIFY(!m_actions->asksWithoutTrash());
        QVERIFY(m_actions->asksForGood());
        QVERIFY(writeFile(at("a.txt")));
        QVERIFY(!m_actions->prepareDelete(m_work, {"a.txt"}, false).ask);
        QVERIFY(m_actions->prepareDelete(m_work, {"a.txt"}, true).ask);
    }

    // The Trash went away after no question was needed: the file stays.
    void neverForGoodWithoutAsking()
    {
        QVERIFY(writeFile(at("a.txt")));
        m_fs->trash = false;
        const TransferTaskInfo task = run(m_queue->addDelete({at("a.txt")}, false));
        QCOMPARE(task.failures.size(), 1);
        QCOMPARE(task.failures[0].kind, TransferErrorKind::NoTrash);
        QVERIFY(!task.canRetry());
        QVERIFY(isThere(at("a.txt")));
    }

    // Shift+Delete asks on a disk with a Trash too; its "do not ask again" is its own.
    void shiftDeleteAsks()
    {
        QVERIFY(writeFile(at("a.txt")));
        const DeleteRequest request = m_actions->prepareDelete(m_work, {"a.txt"}, true);
        QVERIFY(request.ask && request.forGood && request.hasTrash);
        run(m_actions->startDelete(request, true));
        QVERIFY(!isThere(at("a.txt")));
        QVERIFY(!m_actions->asksForGood());
        QVERIFY(m_actions->asksWithoutTrash());
        QCOMPARE(m_fs->trashed.load(), 0);
    }

    // "..", "." and the shown folder itself are never deleted.
    void onlyNamesInTheFolder()
    {
        QVERIFY(writeFile(at("a.txt")));
        QVERIFY(m_actions->prepareDelete(m_work, {"..", ".", "", "../work", m_work}, true).isEmpty());
        QCOMPARE(m_actions->prepareDelete(m_work, {"..", "a.txt", "a.txt"}, false).paths,
                 QStringList{at("a.txt")});
        QVERIFY(m_actions->prepareDelete(QString(), {"a.txt"}, false).isEmpty());
        QCOMPARE(m_actions->startDelete({}), quint64(0));
    }

    // Copy X, then delete X while the copy waits: the delete never goes first.
    void deleteWaitsForTheCopy()
    {
        QVERIFY(writeFile(at("a.txt")));
        QVERIFY(writeFile(at("b.txt")));
        QVERIFY(writeFile(at("other.txt")));
        QVERIFY(QDir().mkpath(at("target")));
        m_fs->gate = true; // the first delete runs and blocks
        const quint64 running = m_queue->addDelete({at("other.txt")}, false);
        const quint64 copy = m_queue->add(TransferKind::Copy, {at("a.txt")}, at("target"));
        const quint64 remove = m_queue->addDelete({at("a.txt")}, false);
        QCOMPARE(m_queue->addDelete({at("a.txt")}, false), quint64(0)); // pressed twice
        QCOMPARE(m_queue->task(copy)->state, TransferState::Queued);
        QVERIFY(!m_queue->task(copy)->waitsForFolders);
        QVERIFY(m_queue->task(remove)->waitsForFolders);
        m_fs->gate = false;
        run(running);
        run(copy);
        run(remove);
        QVERIFY(isThere(at("target/a.txt")));
        QVERIFY(!isThere(at("a.txt")));
        QVERIFY(isThere(at("b.txt")));
    }

    // The real Trash of the system: a folder, and a link whose target stays.
    void realTrash()
    {
        if (!qEnvironmentVariableIsSet("CI"))
            QSKIP("puts objects into the real Trash: only on the CI machines");
        LocalTransferFileSystem fs;
        if (!fs.hasTrash(m_work))
            QSKIP("the disk of the temporary folder has no Trash here");
        QVERIFY(writeFile(at("duo-test-folder/a.txt")));
        QVERIFY(writeFile(at("target/kept.txt")));
        QVERIFY(makeFolderAlias(at("target"), at("duo-test-link")));
        for (const char *name : {"duo-test-folder", "duo-test-link"}) {
            QString detail;
            QString where;
            QVERIFY2(fs.moveToTrash(at(name), &detail, &where), qPrintable(detail));
            QVERIFY(!isThere(at(name)));
            qInfo("%s is now %s", name, qPrintable(where));
        }
        QVERIFY(QFile::exists(at("target/kept.txt")));
    }

    // --- Names

    void names_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<NameProblem>("windows");
        QTest::addColumn<NameProblem>("unixLike");
        const NameProblem ok = NameProblem::None;
        const NameProblem bad = NameProblem::BadCharacter;
        QTest::newRow("plain") << QStringLiteral("Звіт 2026.pdf") << ok << ok;
        QTest::newRow("dot first") << QStringLiteral(".profile") << ok << ok;
        QTest::newRow("empty") << QString() << NameProblem::Empty << NameProblem::Empty;
        QTest::newRow("spaces") << QStringLiteral("  ") << NameProblem::Empty << NameProblem::Empty;
        for (const char c : {'<', '>', ':', '"', '\\', '|', '?', '*'})
            QTest::addRow("character %d", c) << QStringLiteral("a%1b").arg(QLatin1Char(c)) << bad << ok;
        QTest::newRow("slash") << QStringLiteral("a/b") << bad << bad;
        QTest::newRow("NUL character") << QStringLiteral("a") + QChar(0) << bad << bad;
        QTest::newRow("tab") << QStringLiteral("a\tb") << bad << ok;
        QTest::newRow("dot last") << QStringLiteral("a.") << NameProblem::EndsWithDotOrSpace << ok;
        QTest::newRow("space last") << QStringLiteral("a ") << NameProblem::EndsWithDotOrSpace << ok;
        for (const char *device : {"CON", "prn", "Aux", "NUL", "nul.txt", "COM1", "lpt9.tar.gz"})
            QTest::newRow(device) << QString::fromLatin1(device) << NameProblem::Reserved << ok;
        QTest::newRow("COM0") << QStringLiteral("COM0") << ok << ok;
        QTest::newRow("CONSOLE") << QStringLiteral("CONSOLE") << ok << ok;
        QTest::newRow("..") << QStringLiteral("..") << NameProblem::Reserved << NameProblem::Reserved;
        QTest::newRow("too long") << QString(256, QLatin1Char('a')) << NameProblem::TooLong
                                  << NameProblem::TooLong;
        QTest::newRow("128 letters of two bytes") << QString(128, QChar(0x0457)) << ok << NameProblem::TooLong;
    }
    void names()
    {
        QFETCH(QString, name);
        QFETCH(NameProblem, windows);
        QFETCH(NameProblem, unixLike);
        QCOMPARE(checkItemName(name, NameRules::Windows).problem, windows);
        QCOMPARE(checkItemName(name, NameRules::Unix).problem, unixLike);
    }
    void rulesOfTheDisk()
    {
        QCOMPARE(checkItemName(QStringLiteral("a:b?"), NameRules::Windows).character, QLatin1Char(':'));
        QCOMPARE(m_fs->nameRules(m_work), isWindows() ? NameRules::Windows
                                          : isLinux() ? NameRules::Unix
                                                      : NameRules::MacOs);
        // A typed name is never only spaces; a file that is there may have such a name.
        for (const NameRules rules : {NameRules::Windows, NameRules::Unix, NameRules::MacOs}) {
            QCOMPARE(checkItemName(QStringLiteral("  "), rules).problem, NameProblem::Empty);
            QCOMPARE(isNameAllowed(QStringLiteral("  "), rules), rules != NameRules::Windows);
            QVERIFY(!isNameAllowed(QString(), rules));
            QVERIFY(isNameAllowed(QStringLiteral("a.txt"), rules));
        }
    }

    // --- Rename

    void renames()
    {
        QVERIFY(writeFile(at("a.txt"), "data"));
        // The extension may change, without a question.
        const FileActionResult result = m_actions->rename(at("a.txt"), QStringLiteral("б.md"));
        QVERIFY2(result.ok, qPrintable(result.detail));
        QCOMPARE(result.path, at("б.md"));
        QVERIFY(!isThere(at("a.txt")) && isThere(at("б.md")));
        QCOMPARE(steps().size(), 1);
        QCOMPARE(steps().first().kind, ActionKind::Rename);
        QCOMPARE(steps().first().objects.first().from, at("a.txt"));
        QCOMPARE(steps().first().objects.first().path, at("б.md"));
        // The same name: nothing to do, nothing to undo.
        QVERIFY(m_actions->rename(at("б.md"), QStringLiteral("б.md")).ok);
        QCOMPARE(steps().size(), 1);
        // Wrong names are refused before the disk is touched.
        QCOMPARE(m_actions->rename(at("б.md"), QStringLiteral(" ")).check.problem, NameProblem::Empty);
        QCOMPARE(m_actions->rename(at("б.md"), QStringLiteral("x/y")).check.problem,
                 NameProblem::BadCharacter);
        QVERIFY(isThere(at("б.md")));
    }

    void nameTaken()
    {
        QVERIFY(writeFile(at("a.txt"), "a"));
        QVERIFY(writeFile(at("Taken.txt"), "taken"));
        QVERIFY(QDir().mkpath(at("folder")));
        QCOMPARE(m_actions->checkName(at("a.txt"), QStringLiteral("Taken.txt")).problem, NameProblem::Taken);
        QCOMPARE(m_actions->checkName(at("a.txt"), QStringLiteral("folder")).problem, NameProblem::Taken);
        QVERIFY(!m_actions->rename(at("a.txt"), QStringLiteral("Taken.txt")).ok);
        // Windows and macOS ignore case: "taken.TXT" is taken too.
        QCOMPARE(m_actions->checkName(at("a.txt"), QStringLiteral("taken.TXT")).problem,
                 isLinux() ? NameProblem::None : NameProblem::Taken);
        // A copy next to the original (task 024): the original's own name is taken as well.
        QVERIFY(m_actions->checkName(at("a.txt"), QStringLiteral("a.txt")).ok());
        QCOMPARE(m_actions->checkNewName(m_work, QStringLiteral("a.txt")).problem, NameProblem::Taken);
        QCOMPARE(m_actions->checkNewName(m_work, QStringLiteral("x/y")).problem, NameProblem::BadCharacter);
        QVERIFY(m_actions->checkNewName(m_work, QStringLiteral("a (2).txt")).ok());
        // And should somebody take it at the last moment, the system call never replaces.
        QString detail;
        QVERIFY(!m_fs->rename(at("a.txt"), at("Taken.txt"), &detail));
        QVERIFY(!detail.isEmpty());
        QFile taken(at("Taken.txt"));
        QVERIFY(taken.open(QIODevice::ReadOnly));
        QCOMPARE(taken.readAll(), QByteArray("taken"));
    }

    void caseOnly()
    {
        QVERIFY(writeFile(at("photo.jpg"), "data"));
        QVERIFY(writeFile(at("album/1.jpg")));
        QVERIFY(m_actions->checkName(at("photo.jpg"), QStringLiteral("Photo.JPG")).ok());
        const FileActionResult file = m_actions->rename(at("photo.jpg"), QStringLiteral("Photo.JPG"));
        QVERIFY2(file.ok, qPrintable(file.detail));
        QVERIFY(listed(m_work, QStringLiteral("Photo.JPG")));
        QVERIFY(!listed(m_work, QStringLiteral("photo.jpg")));
        const FileActionResult folder = m_actions->rename(at("album"), QStringLiteral("ALBUM"));
        QVERIFY2(folder.ok, qPrintable(folder.detail));
        QVERIFY(listed(m_work, QStringLiteral("ALBUM")));
        QVERIFY(isThere(at("ALBUM/1.jpg")));
        QCOMPARE(QDir(m_work).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden).size(), 2);
    }

    void renameBrokenLink()
    {
        if (!makeSymbolicLink(at("nowhere"), at("broken")))
            QSKIP("this system does not let the test create a symbolic link");
        const FileActionResult result = m_actions->rename(at("broken"), QStringLiteral("still broken"));
        QVERIFY2(result.ok, qPrintable(result.detail));
        QVERIFY(QFileInfo(at("still broken")).isSymbolicLink());
        QVERIFY(!isThere(at("broken")));
    }

    void renameInUse()
    {
        if (!isWindows())
            QSKIP("only Windows refuses to rename an open file");
        QVERIFY(writeFile(at("a.txt")));
        QFile open(at("a.txt"));
        QVERIFY(open.open(QIODevice::ReadOnly));
        const FileActionResult result = m_actions->rename(at("a.txt"), QStringLiteral("b.txt"));
        QVERIFY(!result.ok);
        QVERIFY(result.check.ok());
        QCOMPARE(result.cause, SystemErrorCause::InUse);
        QVERIFY(steps().isEmpty());
    }

    // A folder open in the other pane (and in its tree, with real watches on all of it) is
    // renamed: that pane, its history and its tree follow.
    void otherPaneFollows()
    {
        QVERIFY(writeFile(at("old/sub/inside.txt")));
        QVERIFY(writeFile(at("old/sub/deep/x.txt")));
        QVERIFY(QDir().mkpath(at("zzz")));
        const FolderSourceRegistry registry = FolderSourceRegistry::withBuiltInProviders();
        ListSettings settings;
        PaneList left(*m_state, PaneSide::Left, settings, registry);
        PaneList right(*m_state, PaneSide::Right, settings, registry);
        const QList<TreeRoot> roots{{TreeRootKind::Volume, m_work, QStringLiteral("work")}};
        PaneTree tree(*m_state, PaneSide::Right, settings, registry, [roots] { return roots; });
        m_actions->addPane(&left, nullptr);
        m_actions->addPane(&right, &tree);
        tree.setVisible(true);
        m_state->navigateActiveTab(PaneSide::Right, FolderTarget{at("old")});
        m_state->navigateActiveTab(PaneSide::Right, FolderTarget{at("old/sub")});
        QTRY_COMPARE_WITH_TIMEOUT(right.status(), PaneList::Status::Ready, kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(left.status(), PaneList::Status::Ready, kWaitMs);
        right.focusItemNamed(QStringLiteral("inside.txt"));
        left.focusItemNamed(QStringLiteral("old"));
        FolderTreeModel &nodes = *tree.model();
        QTRY_VERIFY_WITH_TIMEOUT(nodes.indexForPath(at("old/sub")).isValid(), kWaitMs);
        nodes.expandPath(at("old/sub"));
        QTRY_VERIFY_WITH_TIMEOUT(nodes.isIdle() && nodes.indexForPath(at("old/sub/deep")).isValid(), kWaitMs);
        QVERIFY(right.watcher() && right.watcher()->isWatching());

        QSignalSpy places(&right, &PaneList::placeShown);
        QSignalSpy resets(&nodes, &QAbstractItemModel::modelReset);
        const FileActionResult result = m_actions->rename(at("old"), QStringLiteral("zzzz new"));
        QVERIFY2(result.ok, qPrintable(result.detail));

        // At once, without a moment without rows and without a new place.
        QCOMPARE(right.folderPath(), at("zzzz new/sub"));
        QCOMPARE(right.status(), PaneList::Status::Ready);
        QCOMPARE(focusedName(*right.model()), QStringLiteral("inside.txt"));
        QCOMPARE(activeFolderPath(m_state->pane(PaneSide::Right)), at("zzzz new/sub"));
        // The renamed item stays the focused one in the pane that lists it.
        QTRY_VERIFY_WITH_TIMEOUT(namesOf(*left.model()).contains(QStringLiteral("zzzz new")), kWaitMs);
        QCOMPARE(namesOf(*left.model()), (QStringList{"zzz", "zzzz new"}));
        QCOMPARE(focusedName(*left.model()), QStringLiteral("zzzz new"));
        // The tree keeps its branches, in the new order, without starting over.
        QTRY_VERIFY_WITH_TIMEOUT(nodes.isIdle(), kWaitMs);
        QVERIFY(nodes.indexForPath(at("zzzz new/sub/deep")).isValid());
        QVERIFY(!nodes.indexForPath(at("old")).isValid());
        QCOMPARE(nodes.indexForPath(at("zzzz new")).row(), 1);
        QCOMPARE(nodes.selectedPath(), at("zzzz new/sub"));
        QCOMPARE(resets.size(), 0);
        QVERIFY(places.isEmpty());
        // The pane still sees changes, and goes back to the renamed folder.
        QVERIFY(writeFile(at("zzzz new/sub/later.txt")));
        QTRY_VERIFY_WITH_TIMEOUT(namesOf(*right.model()).contains(QStringLiteral("later.txt")), kWaitMs);
        QVERIFY(m_state->goBackInActiveTab(PaneSide::Right));
        QCOMPARE(activeFolderPath(m_state->pane(PaneSide::Right)), at("zzzz new"));
        QTRY_COMPARE_WITH_TIMEOUT(right.status(), PaneList::Status::Ready, kWaitMs);
        QCOMPARE(namesOf(*right.model()), QStringList{"sub"});
    }

    // The other pane is inside the deleted folder: the delete works, the pane goes up.
    void deletesFolderOpenInTheOtherPane()
    {
        QVERIFY(writeFile(at("old/sub/inside.txt")));
        const FolderSourceRegistry registry = FolderSourceRegistry::withBuiltInProviders();
        ListSettings settings;
        PaneList left(*m_state, PaneSide::Left, settings, registry);
        PaneList right(*m_state, PaneSide::Right, settings, registry);
        m_actions->addPane(&left, nullptr);
        m_actions->addPane(&right, nullptr);
        m_state->navigateActiveTab(PaneSide::Right, FolderTarget{at("old/sub")});
        QTRY_COMPARE_WITH_TIMEOUT(right.status(), PaneList::Status::Ready, kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(left.status(), PaneList::Status::Ready, kWaitMs);
        const TransferTaskInfo task =
            run(m_actions->startDelete(m_actions->prepareDelete(m_work, {"old"}, false)));
        QVERIFY2(task.failures.isEmpty(), qPrintable(task.failures.value(0).detail));
        QTRY_COMPARE_WITH_TIMEOUT(right.folderPath(), m_work, kWaitMs);
        QVERIFY(right.vanishedNotice().has_value());
        QTRY_COMPARE_WITH_TIMEOUT(left.model()->rowCount(), 0, kWaitMs);
    }

    void renamedPaths()
    {
        const TargetComparer &c = TargetComparer::standard();
        QCOMPARE(c.renamedPath("/a/b/c d", "/a/b", "/a/x"), QStringLiteral("/a/x/c d"));
        QCOMPARE(c.renamedPath("/a/b", "/a/b/", "/a/x"), QStringLiteral("/a/x"));
        QCOMPARE(c.renamedPath("/a/bc", "/a/b", "/a/x"), QString());
        QCOMPARE(c.renamedPath("/a", "/a/b", "/a/x"), QString());
    }

    // --- New folder

    void newFolder()
    {
        const QString base = QStringLiteral("Нова папка");
        QStringList made;
        for (int i = 0; i < 3; ++i) {
            const FileActionResult result = m_actions->createFolder(m_work, base);
            QVERIFY2(result.ok, qPrintable(result.detail));
            QVERIFY(QFileInfo(result.path).isDir());
            made << QFileInfo(result.path).fileName();
        }
        QCOMPARE(made, (QStringList{"Нова папка", "Нова папка (2)", "Нова папка (3)"}));
        QCOMPARE(steps().size(), 3);
        QCOMPARE(steps().last().kind, ActionKind::NewFolder);
        QCOMPARE(steps().last().objects.first().path, at("Нова папка (3)"));
        // A file with that name takes it too.
        QVERIFY(QDir().rmdir(at("Нова папка (2)")));
        QVERIFY(writeFile(at("Нова папка (2)")));
        QCOMPARE(QFileInfo(m_actions->createFolder(m_work, base).path).fileName(),
                 QStringLiteral("Нова папка (4)"));
    }

    void newFolderInReadOnlyFolder()
    {
        const ReadOnlyFolder readOnly(m_work);
        if (!readOnly.ok)
            QSKIP("the test could not make a folder read-only (it runs as root)");
        const FileActionResult result = m_actions->createFolder(m_work, QStringLiteral("Нова папка"));
        QVERIFY(!result.ok);
        QCOMPARE(result.cause, SystemErrorCause::NoAccess);
        QVERIFY(steps().isEmpty());
    }

    void newFolderInVanishedFolder()
    {
        QVERIFY(m_actions->createFolder(at("gone"), QStringLiteral("x")).folderMissing);
    }

    // --- New file (task 027)

    void newFile()
    {
        const int before = static_cast<int>(everything().size());
        QStringList made;
        for (const char *base : {"Новий текстовий файл.txt", "Новий текстовий файл.txt", "Новий текстовий файл.txt",
                                 "Новий файл.md", "Новий файл", "Новий файл"}) {
            const FileActionResult result = m_actions->createFile(m_work, QString::fromUtf8(base));
            QVERIFY2(result.ok, qPrintable(result.detail));
            QVERIFY(QFileInfo(result.path).isFile());
            QCOMPARE(QFileInfo(result.path).size(), 0);
            made << QFileInfo(result.path).fileName();
        }
        QCOMPARE(made, (QStringList{"Новий текстовий файл.txt", "Новий текстовий файл (2).txt",
                                    "Новий текстовий файл (3).txt", "Новий файл.md", "Новий файл", "Новий файл (2)"}));
        QCOMPARE(everything().size(), before + made.size()); // no temporary file is left
        QCOMPARE(steps().size(), made.size());
        QCOMPARE(steps().last().kind, ActionKind::NewFile);
        QCOMPARE(steps().last().objects.first().path, at("Новий файл (2)"));
    }

    // The name appears between the look and the rename: that file stays, the new one gets a number.
    void newFileNeverReplaces()
    {
        m_fs->beforeRename = [](const QString &to) { writeFile(to, "somebody else's"); };
        const FileActionResult result = m_actions->createFile(m_work, QStringLiteral("a new one.txt"));
        QVERIFY(result.ok);
        QCOMPARE(result.path, at("a new one (2).txt"));
        QCOMPARE(QFileInfo(result.path).size(), 0);
        QFile other(at("a new one.txt"));
        QVERIFY(other.open(QIODevice::ReadOnly));
        QCOMPARE(other.readAll(), QByteArray("somebody else's"));
    }

    void newFileWhereItCannotBe()
    {
        const FileActionResult gone = m_actions->createFile(at("gone"), QStringLiteral("x.txt"));
        QVERIFY(!gone.ok && gone.folderMissing);
        QVERIFY(steps().isEmpty());
        const QStringList before = everything();
        const ReadOnlyFolder readOnly(m_work);
        if (!readOnly.ok)
            QSKIP("the test could not make a folder read-only (it runs as root)");
        const FileActionResult refused = m_actions->createFile(m_work, QStringLiteral("x.txt"));
        QVERIFY(!refused.ok && !refused.folderMissing);
        QCOMPARE(refused.cause, SystemErrorCause::NoAccess);
        QCOMPARE(everything(), before);
        QVERIFY(steps().isEmpty());
    }

    // Create and the first name are one step.
    void newFileAndItsNameAreOneStep()
    {
        const FileActionResult made = m_actions->createFile(m_work, QStringLiteral("x.txt"));
        QVERIFY(m_actions->rename(made.path, QStringLiteral("нотатки.txt"), true).ok);
        QCOMPARE(steps().size(), 1);
        QCOMPARE(steps().last().name, QStringLiteral("нотатки.txt"));
        run(m_actions->history().start(m_actions->history().prepare(false)));
        QVERIFY(!isThere(at("x.txt")) && !isThere(at("нотатки.txt")));
        QCOMPARE(m_fs->trashed.load(), 1);
    }

    // --- New file by its name (task 034)

    // The name is taken as it is: ".txt" kept, changed, or deleted (no extension); never one added.
    void newFileExactName()
    {
        for (const char *name : {"нотатки.txt", "report.md", "list.csv", "README", "archive.tar.gz"}) {
            const FileActionResult result = m_actions->createFile(m_work, QString::fromUtf8(name), false);
            QVERIFY2(result.ok, name);
            QCOMPARE(QFileInfo(result.path).fileName(), QString::fromUtf8(name));
        }
        QVERIFY(!isThere(at("README.txt")));
        QCOMPARE(steps().size(), 5);
    }

    // A typed name that is taken creates nothing under another name; the untouched first name gets "(2)".
    void newFileTakenName()
    {
        writeFile(at("report.md"), "mine");
        const QStringList before = everything();
        const FileActionResult typed = m_actions->createFile(m_work, QStringLiteral("report.md"), false);
        QVERIFY(!typed.ok);
        QCOMPARE(typed.check.problem, NameProblem::Taken);
        QCOMPARE(everything(), before); // no temporary file is left either
        QVERIFY(steps().isEmpty());
        QCOMPARE(m_actions->checkNewFileName(m_work, QStringLiteral("report.md")).problem, NameProblem::Taken);
        const FileActionResult numbered = m_actions->createFile(m_work, QStringLiteral("report.md"), true);
        QVERIFY(numbered.ok);
        QCOMPARE(numbered.path, at("report (2).md"));
        // Somebody else takes the name between the look and the rename: refused, not numbered.
        m_fs->beforeRename = [](const QString &to) { writeFile(to, "somebody else's"); };
        const FileActionResult raced = m_actions->createFile(m_work, QStringLiteral("late.txt"), false);
        QVERIFY(!raced.ok);
        QCOMPARE(raced.check.problem, NameProblem::Taken);
        QVERIFY(!isThere(at("late (2).txt")));
    }

    // Refused with the reason, as rename does; nothing on disk.
    void newFileRefusedNames()
    {
        const QStringList before = everything();
        QCOMPARE(m_actions->checkNewFileName(m_work, QStringLiteral("a/b.txt")).problem, NameProblem::PathSeparator);
        QCOMPARE(m_actions->checkNewFileName(m_work, QStringLiteral("a\\b.txt")).problem, NameProblem::PathSeparator);
        QCOMPARE(m_actions->checkNewFileName(m_work, QStringLiteral("   ")).problem, NameProblem::Empty);
        QCOMPARE(m_actions->checkNewFileName(m_work, QString()).problem, NameProblem::Empty);
        if (duo::tests::isWindows())
            QCOMPARE(m_actions->checkNewFileName(m_work, QStringLiteral("name.")).problem, NameProblem::EndsWithDotOrSpace);
        for (const QString &name : {QStringLiteral("a/b.txt"), QStringLiteral("a\\b.txt"), QStringLiteral("   ")}) {
            const FileActionResult result = m_actions->createFile(m_work, name, false);
            QVERIFY(!result.ok && !result.check.ok());
        }
        QCOMPARE(everything(), before);
        QVERIFY(steps().isEmpty());
    }

    // A template of the extension gives the new file its data; without one the file is empty.
    void newFileFromTemplate()
    {
        const QString templates = at("templates");
        QVERIFY(QDir().mkpath(templates));
        writeFile(templates + QStringLiteral("/Document.DOCX"), "PK template");
        writeFile(templates + QStringLiteral("/.gitignore"), "not a template of anything");
        m_actions->setFileTemplates(platform::createFolderTemplates(templates));
        const FileActionResult made = m_actions->createFile(m_work, QStringLiteral("письмо.docx"), false);
        QVERIFY(made.ok);
        QFile file(made.path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("PK template"));
        file.close();
        for (const char *name : {"no template.xyz", "gitignore", "no extension"}) {
            const FileActionResult empty = m_actions->createFile(m_work, QString::fromUtf8(name), false);
            QVERIFY(empty.ok);
            QCOMPARE(QFileInfo(empty.path).size(), 0);
        }
        // One Ctrl+Z step removes it.
        const qsizetype stepsBefore = steps().size();
        run(m_actions->history().start(m_actions->history().prepare(false)));
        QCOMPARE(steps().size(), stepsBefore - 1);
    }

    void folderTemplates()
    {
        const QString templates = at("templates");
        QVERIFY(QDir().mkpath(templates));
        writeFile(templates + QStringLiteral("/b.odt"), "b");
        writeFile(templates + QStringLiteral("/a.ODT"), "a");
        writeFile(templates + QStringLiteral("/archive.tar.gz"), "gz");
        writeFile(templates + QStringLiteral("/.md"), "only a dot");
        const auto folder = platform::createFolderTemplates(templates);
        QCOMPARE(folder->templateFor(QStringLiteral("odt")).file, templates + QStringLiteral("/a.ODT")); // by name
        QCOMPARE(folder->templateFor(QStringLiteral("gz")).file, templates + QStringLiteral("/archive.tar.gz"));
        QVERIFY(folder->templateFor(QStringLiteral("tar.gz")).isEmpty());
        QVERIFY(folder->templateFor(QStringLiteral("md")).isEmpty()); // ".md" starts with its only dot
        QVERIFY(folder->templateFor(QStringLiteral("txt")).isEmpty());
        QVERIFY(platform::createFolderTemplates({})->templateFor(QStringLiteral("odt")).isEmpty());
    }

    // The system's own: on Windows the "ShellNew" of .zip has Data (an empty archive), read from the
    // registry; no program is ever run.
    void systemTemplates()
    {
        const auto system = platform::createFileTemplates();
        QVERIFY(system->templateFor(QString()).isEmpty());
        QVERIFY(system->templateFor(QStringLiteral("a/b")).isEmpty());
        QVERIFY(system->templateFor(QStringLiteral("no-such-extension-034")).isEmpty());
        if (!duo::tests::isWindows())
            QSKIP("the registry entry of .zip is a Windows one");
        const platform::FileTemplate zip = system->templateFor(QStringLiteral("zip"));
        if (zip.data.isEmpty() && zip.file.isEmpty())
            QSKIP("this Windows has no ShellNew entry for .zip");
        if (!zip.data.isEmpty())
            QVERIFY(zip.data.startsWith("PK"));
    }

private:
    QStringList everything() const
    {
        return QDir(m_work).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    }
    QString at(const char *name) const { return m_work + QLatin1Char('/') + QString::fromUtf8(name); }
    const QList<ActionStep> &steps() const { return m_actions->history().undoSteps(); }
    // Waits until the task ends and is announced.
    TransferTaskInfo run(quint64 id)
    {
        const auto finished = [&] {
            const std::optional<TransferTaskInfo> task = m_queue->task(id);
            return task && isFinishedTransferState(task->state);
        };
        if (!QTest::qWaitFor(finished, kWaitMs))
            qWarning("the task did not finish");
        QTest::qWait(3 * TransferQueue::kNotifyMs);
        return m_queue->task(id).value_or(TransferTaskInfo{});
    }

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_work;
    std::shared_ptr<FakeFileSystem> m_fs;
    std::unique_ptr<TransferQueue> m_queue;
    std::unique_ptr<WindowLayoutState> m_state;
    std::unique_ptr<FileActions> m_actions;
};

QTEST_GUILESS_MAIN(TestFileActions)

#include "tst_file_actions.moc"
