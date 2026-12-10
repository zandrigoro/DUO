// Task 027: opening files (FileOpener and the real window with a fake launcher), the new file in the
// window, and the keyboard at the start. Without a screen (Qt's "offscreen" platform); no program is
// started.

#include <QAbstractItemView>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMouseEvent>
#include <QMutex>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>
#include <utility>

#include "duo/core/actions/file_actions.h"
#include "duo/core/actions/file_clipboard.h"
#include "duo/core/actions/file_drag.h"
#include "duo/core/actions/file_opener.h"
#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/history/history_store.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/transfers/transfer_queue.h"
#include "duo/core/tree/pane_tree.h"
#include "file_action_texts.h"
#include "delete_question.h"
#include "main_window.h"
#include "pane_widget.h"
#include "qt_clipboard.h"
#include "rename_editor.h"
#include "status_message.h"
#include "test_support.h"

using namespace duo::core;
using namespace duo::app;
using platform::OpenResult;
using platform::OpenStatus;

namespace {

constexpr int kWaitMs = 20000;

// Answers by the extension of the file.
class FakeLauncher : public platform::DefaultAppLauncher
{
public:
    OpenResult openPath(const QString &path) override
    {
        if (gated.loadAcquire())
            gate.acquire();
        const QMutexLocker lock(&m_mutex);
        m_paths << path;
        if (path.endsWith(QLatin1String(".xyz")))
            return {OpenStatus::NoProgram};
        if (path.endsWith(QLatin1String(".no")))
            return {OpenStatus::Cancelled};
        return {};
    }
    QStringList paths()
    {
        const QMutexLocker lock(&m_mutex);
        return m_paths;
    }

    QAtomicInt gated = 0;
    QSemaphore gate;

private:
    QMutex m_mutex;
    QStringList m_paths;
};

Workspace workspaceWith(const QString &path)
{
    const auto pane = [&path] {
        TabSet set;
        set.tabs.emplace_back(FolderTarget{path});
        PaneState state;
        state.tabSets.push_back(std::move(set));
        return state;
    };
    Workspace workspace;
    workspace.left = pane();
    workspace.right = pane();
    return workspace;
}

// A Trash of our own (the folder next to the work folder) that takes one byte.
class SmallTrash : public platform::LocalTransferFileSystem
{
public:
    explicit SmallTrash(const QString &folder) : m_folder(folder) {}
    bool hasTrash(const QString &) override { return true; }
    std::optional<qint64> trashLimit(const QString &) override { return 1; }
    bool moveToTrash(const QString &path, QString *detail, QString *where) override
    {
        QDir().mkpath(m_folder);
        *where = QDir(m_folder).filePath(QFileInfo(path).fileName());
        return rename(path, *where, detail);
    }

private:
    QString m_folder;
};

// DUO as main() puts it together.
struct Duo
{
    explicit Duo(const QString &folder, const QString &historyFile)
        : state(workspaceWith(folder))
        , registry(FolderSourceRegistry::withBuiltInProviders())
        , leftList(state, PaneSide::Left, settings, registry)
        , rightList(state, PaneSide::Right, settings, registry)
        , leftTree(state, PaneSide::Left, settings, registry)
        , rightTree(state, PaneSide::Right, settings, registry)
        , history(journal, historyFile, false)
        , fs(std::make_shared<SmallTrash>(QFileInfo(folder).absolutePath() + QStringLiteral("/trash")))
        , queue(fs)
        , actions(fs, queue, state)
        , clipboard(systemClipboard, queue)
        , launcher(std::make_shared<FakeLauncher>())
        , opener(launcher)
        , drag(fs, queue)
        , finished(&opener, &FileOpener::finished)
        , window(state, settings, leftList, rightList, leftTree, rightTree, history, queue, actions, clipboard,
                 opener, drag)
    {
        actions.addPane(&leftList, &leftTree);
        actions.addPane(&rightList, &rightTree);
        window.show();
    }

    PaneWidget *pane() const { return window.pane(PaneSide::Left); }
    QAbstractItemView *view() const { return pane()->currentView(); }
    FileListModel *model() { return leftList.model(); }
    bool ready() const { return leftList.status() == PaneList::Status::Ready; }
    QString focused()
    {
        const int row = model()->focusedRow();
        return row < 0 ? QString() : model()->itemAt(row).name;
    }
    void select(const QStringList &names) { model()->selectNames(names, Qt::CaseSensitive); }
    QPoint at(const QString &name)
    {
        for (int row = 0; row < model()->rowCount(); ++row) {
            if (model()->itemAt(row).name == name) {
                view()->scrollTo(model()->index(row, 0));
                return view()->visualRect(model()->index(row, 0)).center();
            }
        }
        return {};
    }
    void doubleClick(const QString &name, Qt::MouseButton button = Qt::LeftButton,
                     Qt::KeyboardModifiers modifiers = {})
    {
        const QPoint point = at(name);
        QTest::mouseClick(view()->viewport(), button, modifiers, point);
        QTest::mouseDClick(view()->viewport(), button, modifiers, point);
    }
    // All reports have come; nothing more is on its way.
    QStringList opened(int reports)
    {
        if (!QTest::qWaitFor([&] { return finished.size() >= reports; }, kWaitMs))
            qWarning("no report");
        QTest::qWait(100);
        if (finished.size() != reports)
            qWarning("%d reports", int(finished.size()));
        return launcher->paths();
    }

    WindowLayoutState state;
    ListSettings settings;
    FolderSourceRegistry registry;
    PaneList leftList;
    PaneList rightList;
    PaneTree leftTree;
    PaneTree rightTree;
    HistoryJournal journal;
    HistoryStore history;
    std::shared_ptr<platform::TransferFileSystem> fs;
    TransferQueue queue;
    FileActions actions;
    QtClipboard systemClipboard;
    FileClipboard clipboard;
    std::shared_ptr<FakeLauncher> launcher;
    FileOpener opener;
    FileDrag drag;
    QSignalSpy finished;
    MainWindow window;
};

} // namespace

class TestOpenFiles : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        // Without links above it (macOS /var), so paths compare as written.
        m_work = QFileInfo(m_dir->path()).canonicalFilePath() + QStringLiteral("/work");
        QVERIFY(QDir().mkpath(m_work + QStringLiteral("/folder")));
        for (const char *name : {"a.txt", "b.txt", "c.txt", "звіт.xyz"})
            QVERIFY(write(at(name)));
        m_duo = std::make_unique<Duo>(m_work, m_dir->filePath(QStringLiteral("history.json")));
        QVERIFY(QTest::qWaitFor([this] { return m_duo->ready() && m_duo->model()->rowCount() == 5; }, kWaitMs));
    }
    void cleanup()
    {
        m_duo.reset();
        m_dir.reset();
    }

    // --- Delete (task 028): the question comes only for what does not fit in the Trash.

    void asksAboutWhatDoesNotFitInTheTrash()
    {
        QFile large(at("a.txt"));
        QVERIFY(large.open(QIODevice::WriteOnly) && large.write("12345") == 5);
        large.close();
        const auto press = [this] {
            m_duo->select({QStringLiteral("a.txt"), QStringLiteral("b.txt")});
            m_duo->window.runFileAction(FileAction::Delete);
            return QTest::qWaitFor([this] { return m_duo->window.deleteQuestion() != nullptr; }, kWaitMs);
        };
        const auto over = [this] {
            return QTest::qWaitFor([this] { return !m_duo->queue.hasActiveTasks(); }, kWaitMs);
        };
        QVERIFY(press());
        m_duo->window.deleteQuestion()->reject();
        QVERIFY(over());
        QTest::qWait(300);
        QVERIFY(!m_duo->window.deleteQuestion()); // once
        QVERIFY(QFile::exists(at("a.txt")) && QFile::exists(at("b.txt")));

        // Cancelled in the status bar: the question closes by itself.
        QVERIFY(press());
        m_duo->queue.cancelAll();
        QVERIFY(over());
        QTRY_VERIFY_WITH_TIMEOUT(!m_duo->window.deleteQuestion(), kWaitMs);
        QVERIFY(QFile::exists(at("a.txt")) && QFile::exists(at("b.txt")));

        QVERIFY(press());
        m_duo->window.deleteQuestion()->accept();
        QVERIFY(over());
        QVERIFY(!QFile::exists(at("a.txt")) && !QFile::exists(at("b.txt")));
        const QDir trash(QFileInfo(m_work).absolutePath() + QStringLiteral("/trash"));
        QCOMPARE(trash.entryList(QDir::Files), QStringList{QStringLiteral("b.txt")});
        QTest::qWait(300);
        QVERIFY(!m_duo->window.deleteQuestion());
    }

    // --- FileOpener

    void missingFileIsNotGivenToTheSystem()
    {
        open({at("gone.txt"), at("a.txt")});
        QCOMPARE(m_duo->opened(1), QStringList{at("a.txt")});
        const auto report = m_duo->finished.first().first().value<OpenReport>();
        QCOMPARE(report.opened, 1);
        QCOMPARE(report.failures.size(), 1);
        QCOMPARE(report.failures.first().path, at("gone.txt"));
        QCOMPARE(report.failures.first().result.status, OpenStatus::Missing);
    }

    void nothingToOpen()
    {
        open({});
        QCOMPARE(m_duo->opened(0), QStringList());
    }

    // The window does not wait for the system, and one that waits does not stop the next.
    void doesNotWait()
    {
        m_duo->launcher->gated.storeRelease(1);
        open({at("a.txt")});
        open({at("b.txt")});
        QTest::qWait(50);
        QVERIFY(m_duo->launcher->paths().isEmpty());
        m_duo->launcher->gate.release(2);
        QStringList paths = m_duo->opened(2);
        paths.sort();
        QCOMPARE(paths, (QStringList{at("a.txt"), at("b.txt")}));
    }

    // --- Enter and the mouse in the real window

    void enter()
    {
        m_duo->select({QStringLiteral("b.txt")});
        QTest::keyClick(m_duo->view(), Qt::Key_Return);
        QCOMPARE(m_duo->opened(1), QStringList{at("b.txt")});
        QTest::keyClick(m_duo->view(), Qt::Key_Enter, Qt::KeypadModifier);
        QCOMPARE(m_duo->opened(2).size(), 2);
        // Held down, it starts nothing more; nor with a modifier.
        QKeyEvent held(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier, QString(), true);
        QCoreApplication::sendEvent(m_duo->view(), &held);
        QTest::keyClick(m_duo->view(), Qt::Key_Return, Qt::ControlModifier);
        QCOMPARE(m_duo->opened(2).size(), 2);
        QVERIFY(m_duo->window.statusMessage()->shownText().isEmpty());
    }

    void enterWithSeveral()
    {
        m_duo->select({QStringLiteral("a.txt"), QStringLiteral("c.txt")});
        QTest::keyClick(m_duo->view(), Qt::Key_Return);
        QCOMPARE(m_duo->opened(1), (QStringList{at("a.txt"), at("c.txt")}));
    }

    void enterOnAFolder()
    {
        m_duo->select({QStringLiteral("folder")});
        QTest::keyClick(m_duo->view(), Qt::Key_Return);
        QTRY_COMPARE(m_duo->pane()->shownFolder(), at("folder"));
        QCOMPARE(m_duo->opened(0), QStringList());
    }

    // The keyboard is on a file; a folder selected with it is left out, and the status bar says so.
    void foldersAmongFiles()
    {
        m_duo->select({QStringLiteral("a.txt"), QStringLiteral("folder")});
        for (int row = 0; row < m_duo->model()->rowCount(); ++row) {
            if (m_duo->model()->itemAt(row).name == QLatin1String("a.txt"))
                m_duo->model()->setFocusedRow(row);
        }
        QCOMPARE(m_duo->model()->selection().items, 2);
        QTest::keyClick(m_duo->view(), Qt::Key_Return);
        QCOMPARE(m_duo->opened(1), QStringList{at("a.txt")});
        QCOMPARE(m_duo->pane()->shownFolder(), m_work);
        QCOMPARE(m_duo->window.statusMessage()->shownText(), lastText());
        QVERIFY(!lastText().isEmpty());
    }

    void atMostTen()
    {
        QStringList names;
        QStringList paths;
        for (int i = 10; i < 35; ++i) {
            names << QStringLiteral("photo %1.jpg").arg(i);
            paths << at("") + names.last();
            QVERIFY(write(paths.last()));
        }
        m_duo->leftList.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(m_duo->model()->rowCount(), 30, kWaitMs);
        m_duo->select(names);
        QTest::keyClick(m_duo->view(), Qt::Key_Return);
        QCOMPARE(m_duo->opened(1), paths.first(10));
        QCOMPARE(m_duo->window.statusMessage()->shownText(), lastText());
        QVERIFY(lastText().contains(QStringLiteral("10")) && lastText().contains(QStringLiteral("25")));
    }

    void doubleClick_data()
    {
        QTest::addColumn<ViewMode>("mode");
        QTest::newRow("table") << ViewMode::Table;
        QTest::newRow("icons") << ViewMode::Icons;
    }
    void doubleClick()
    {
        QFETCH(ViewMode, mode);
        m_duo->state.setActiveTabViewMode(PaneSide::Left, mode);
        QTest::qWait(50);
        // Not with the right button, Ctrl or Shift: nothing starts by accident.
        m_duo->doubleClick(QStringLiteral("b.txt"), Qt::RightButton);
        m_duo->doubleClick(QStringLiteral("b.txt"), Qt::MiddleButton);
        m_duo->doubleClick(QStringLiteral("b.txt"), Qt::LeftButton, Qt::ControlModifier);
        m_duo->doubleClick(QStringLiteral("b.txt"), Qt::LeftButton, Qt::ShiftModifier);
        QCOMPARE(m_duo->opened(0), QStringList());
        m_duo->doubleClick(QStringLiteral("b.txt"));
        QCOMPARE(m_duo->opened(1), QStringList{at("b.txt")});
        m_duo->doubleClick(QStringLiteral("folder"));
        QTRY_COMPARE(m_duo->pane()->shownFolder(), at("folder"));
        QCOMPARE(m_duo->opened(1).size(), 1);
    }

    // A mouse button set to "double-click" sends two presses with one time stamp (013-fix-1).
    void programmedDoubleClick()
    {
        QWidget *viewport = m_duo->view()->viewport();
        const QPointF point = m_duo->at(QStringLiteral("c.txt"));
        for (int i = 0; i < 2; ++i) {
            QMouseEvent press(QEvent::MouseButtonPress, point, viewport->mapToGlobal(point), Qt::LeftButton,
                              Qt::LeftButton, Qt::NoModifier);
            press.setTimestamp(123456);
            QCoreApplication::sendEvent(viewport, &press);
            QMouseEvent release(QEvent::MouseButtonRelease, point, viewport->mapToGlobal(point), Qt::LeftButton,
                                Qt::NoButton, Qt::NoModifier);
            release.setTimestamp(123456);
            QCoreApplication::sendEvent(viewport, &release);
        }
        QCOMPARE(m_duo->opened(1), QStringList{at("c.txt")});
    }

    void failureInTheStatusBar()
    {
        m_duo->select({QStringLiteral("звіт.xyz")});
        QTest::keyClick(m_duo->view(), Qt::Key_Return);
        QCOMPARE(m_duo->opened(1), QStringList{at("звіт.xyz")});
        QVERIFY(lastText().contains(QStringLiteral(".xyz")));
        QCOMPARE(m_duo->window.statusMessage()->shownText(), lastText());
    }

    // --- The window

    void keyboardAtTheStart()
    {
        QCOMPARE(m_duo->window.focusWidget(), m_duo->view());
        QCOMPARE(m_duo->state.activePane(), PaneSide::Left);
    }

    void newTextFile()
    {
        const QString name = FileActionTexts::newItemName(FileAction::NewTextFile);
        QTest::keyClick(m_duo->view(), Qt::Key_F4, Qt::ShiftModifier);
        QTRY_VERIFY_WITH_TIMEOUT(m_duo->pane()->renameEditor(), kWaitMs);
        RenameEditor *editor = m_duo->pane()->renameEditor();
        QCOMPARE(editor->text(), name);
        QCOMPARE(editor->selectedText(), name.chopped(4)); // without ".txt"
        QCOMPARE(m_duo->focused(), name);
        QTest::keyClicks(editor, QStringLiteral("notes"));
        QTest::keyClick(editor, Qt::Key_Return);
        QVERIFY(QFile::exists(at("notes.txt")));
        QVERIFY(!QFile::exists(at("") + name));
        QCOMPARE(m_duo->actions.history().undoSteps().size(), 1);
        QCOMPARE(m_duo->opened(0), QStringList()); // created, not opened
        QTRY_COMPARE_WITH_TIMEOUT(m_duo->focused(), QStringLiteral("notes.txt"), kWaitMs);
        QTest::keyClick(m_duo->view(), Qt::Key_Return);
        QCOMPARE(m_duo->opened(1), QStringList{at("notes.txt")});
    }

    void escapeKeepsTheFirstName()
    {
        m_duo->window.runFileAction(FileAction::NewOtherFile);
        QTRY_VERIFY_WITH_TIMEOUT(m_duo->pane()->renameEditor(), kWaitMs);
        const QString name = FileActionTexts::newItemName(FileAction::NewOtherFile);
        QCOMPARE(m_duo->pane()->renameEditor()->selectedText(), name);
        QTest::keyClicks(m_duo->pane()->renameEditor(), QStringLiteral("x"));
        QTest::keyClick(m_duo->pane()->renameEditor(), Qt::Key_Escape);
        QVERIFY(!m_duo->pane()->renameEditor());
        QVERIFY(QFile::exists(at("") + name));
    }

    void noFolderToCreateIn()
    {
        m_duo->pane()->openFolder(at("not there"));
        QTRY_COMPARE_WITH_TIMEOUT(m_duo->leftList.status(), PaneList::Status::Unavailable, kWaitMs);
        m_duo->window.runFileAction(FileAction::NewTextFile);
        QCOMPARE(m_duo->window.statusMessage()->shownText(),
                 FileActionTexts::notCreated(FileActionTexts::noFolderReason(PaneList::Status::Unavailable), false));
    }

private:
    QString at(const char *name) const { return m_work + QLatin1Char('/') + QString::fromUtf8(name); }
    void open(const QStringList &paths)
    {
        ItemsToOpen items;
        items.files = paths;
        m_duo->opener.open(items);
    }
    static bool write(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write("x") == 1;
    }
    // The words for the last report.
    QString lastText() const
    {
        return FileActionTexts::notOpened(m_duo->finished.last().first().value<OpenReport>());
    }

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_work;
    std::unique_ptr<Duo> m_duo;
};

int main(int argc, char *argv[])
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    // On Windows this platform looks for fonts in Qt's own folder, which has none.
    if (duo::tests::isWindows())
        qputenv("QT_QPA_FONTDIR", qgetenv("WINDIR") + "/Fonts");
    QApplication app(argc, argv);
    TestOpenFiles test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_open_files.moc"
