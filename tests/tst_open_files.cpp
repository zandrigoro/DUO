// Task 027: opening files (FileOpener and the real window with a fake launcher), the new file in the
// window, and the keyboard at the start. Without a screen (Qt's "offscreen" platform); no program is
// started.

#include <QAbstractItemView>
#include <QMenu>
#include <QPushButton>
#include <QLabel>
#include "viewer.h"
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
#include "duo/core/platform/file_templates.h"
#include "file_action_texts.h"
#include "file_list_view.h"
#include "icon_list_view.h"
#include "delete_question.h"
#include "main_window.h"
#include "pane_widget.h"
#include "qt_clipboard.h"
#include "rename_editor.h"
#include "status_message.h"
#include "test_support.h"
#include "transfer_windows.h"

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
        actions.setFileTemplates(platform::createFolderTemplates({})); // no template: empty files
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

    QPushButton *button(const QString &text)
    {
        for (auto *b : m_duo->window.findChildren<QPushButton *>()) {
            if (b->isVisible() && b->text() == text)
                return b;
        }
        return nullptr;
    }

    void viewer()
    {
        auto &duo = *m_duo;
        auto *viewer = duo.window.findChild<Viewer *>();
        auto *other = duo.window.pane(PaneSide::Right);
        QVERIFY(viewer);
        duo.select({"a.txt"});
        QTest::keyClick(duo.view(), Qt::Key_F3);
        QVERIFY(duo.state.viewer());
        QTRY_VERIFY(button("Wrap lines"));
        button("Wrap lines")->click();
        QVERIFY(button("Wrap lines")->isChecked());
        QTest::keyClick(duo.view(), Qt::Key_Down);
        QTRY_COMPARE(viewer->path(), at("b.txt"));
        QVERIFY(!other->isVisible());
        QTRY_VERIFY(button(QStringLiteral("✕")));
        button(QStringLiteral("✕"))->click();
        QVERIFY(!duo.state.viewer());
        QVERIFY(other->isVisible());
        duo.select({"folder"});
        QVERIFY(button("View"));
        button("View")->click();
        QTRY_COMPARE(other->shownFolder(), at("folder"));
        QVERIFY(!viewer->isVisible());
        QTest::keyClick(duo.view(), Qt::Key_Tab);
        QVERIFY(!duo.state.viewer());
        QCOMPARE(duo.state.activePane(), PaneSide::Right);
        QCOMPARE(other->shownFolder(), at("folder"));
        other->navigator().goBack();
        QTRY_COMPARE(other->shownFolder(), m_work);
        duo.rightList.focusItemNamed("a.txt");
        QTest::keyClick(other->currentView(), Qt::Key_F3);
        QTRY_VERIFY(viewer->isVisible());
        QVERIFY(!duo.pane()->isVisible());
        QTest::keyClick(other->currentView(), Qt::Key_F3);
        QVERIFY(!viewer->isVisible());
        duo.state.setOnePane(true);
        button("View")->click();
        QTRY_VERIFY(viewer->isVisible());
        QVERIFY(!other->isVisible());
        QTest::keyClick(viewer, Qt::Key_Escape);
        QVERIFY(other->isVisible());
        QVERIFY(!duo.state.viewer());
    }

    void viewerClickAndCard()
    {
        auto &duo = *m_duo;
        duo.select({"folder"});
        QTest::keyClick(duo.view(), Qt::Key_F3);
        auto *other = duo.window.pane(PaneSide::Right);
        QTRY_COMPARE(other->shownFolder(), at("folder"));
        QTest::mouseClick(other->currentView()->viewport(), Qt::LeftButton);
        QVERIFY(!duo.state.viewer());
        QCOMPARE(other->shownFolder(), at("folder"));
        QFile card(at("звіт.xyz"));
        QVERIFY(card.open(QIODevice::WriteOnly));
        card.write(QByteArray(100, '\0'));
        card.close();
        duo.state.setActivePane(PaneSide::Left);
        duo.select({QStringLiteral("звіт.xyz")});
        QTest::keyClick(duo.view(), Qt::Key_F3);
        QTRY_VERIFY(button("Open (Enter)"));
        button("Open (Enter)")->click();
        QTRY_COMPARE(duo.launcher->paths(), QStringList{card.fileName()});
    }

    void viewerFollowsIconClicks()
    {
        auto &duo = *m_duo;
        duo.state.setActiveTabViewMode(PaneSide::Left, ViewMode::Icons);
        auto *viewer = duo.window.findChild<Viewer *>();
        QVERIFY(viewer);
        duo.select({"a.txt"});
        QTest::keyClick(duo.view(), Qt::Key_F3);
        QTRY_COMPARE(viewer->path(), at("a.txt"));
        QTRY_VERIFY(!duo.at("c.txt").isNull());
        QTest::mouseClick(duo.view()->viewport(), Qt::LeftButton, Qt::NoModifier, duo.at("c.txt"));
        QTRY_COMPARE(viewer->path(), at("c.txt"));
    }

    void viewerPicture()
    {
        QImage image(1200, 800, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QVERIFY(image.save(at("photo.png")));
        m_duo->leftList.refresh();
        QTRY_COMPARE(m_duo->model()->rowCount(), 6);
        m_duo->leftList.focusItemNamed("photo.png");
        QTRY_COMPARE(m_duo->focused(), QStringLiteral("photo.png"));
        QTest::keyClick(m_duo->view(), Qt::Key_F3);
        QTRY_VERIFY(button("Fit"));
        QVERIFY(button("Fit")->isChecked());
        button("100%")->click();
        QVERIFY(button("100%")->isChecked());
        QVERIFY(!button("Fit")->isChecked());
        button("Fit")->click();
        QVERIFY(button("Fit")->isChecked());
        auto *viewer = m_duo->window.findChild<Viewer *>();
        QTest::mouseClick(viewer, Qt::LeftButton);
        QVERIFY(!m_duo->state.viewer());
        QCOMPARE(m_duo->state.activePane(), PaneSide::Right);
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

    // Several reasons are only counted in the line; "Details" lists them, one line per reason (task 035).
    void detailsOfSeveralReasons()
    {
        QVERIFY(write(at("d.xyz")));
        QVERIFY(write(at("x.no"))); // the fake system: the user said no
        m_duo->leftList.refresh();
        QTRY_COMPARE_WITH_TIMEOUT(m_duo->model()->rowCount(), 7, kWaitMs);
        m_duo->select({QStringLiteral("a.txt"), QStringLiteral("звіт.xyz"), QStringLiteral("d.xyz"),
                       QStringLiteral("x.no")});
        QTest::keyClick(m_duo->view(), Qt::Key_Return);
        QCOMPARE(m_duo->opened(1).size(), 4);
        StatusMessage *message = m_duo->window.statusMessage();
        QCOMPARE(message->shownText(), lastText());
        QVERIFY(lastText().contains(QStringLiteral("1")) && lastText().contains(QStringLiteral("4")));
        QVERIFY(message->detailsLink()->isVisibleTo(message));
        QVERIFY(!m_duo->window.notOpenedDetails());
        message->detailsLink()->click();
        ReasonsWindow *details = m_duo->window.notOpenedDetails();
        QVERIFY(details && details->isVisible());
        const QAbstractItemModel *model = details->tree()->model();
        QCOMPARE(model->rowCount(), 2);
        const QString first = model->index(0, 0).data().toString();
        QVERIFY2(first.contains(QStringLiteral(".xyz")) && first.endsWith(QStringLiteral(": 2")), qPrintable(first));
        QCOMPARE(model->rowCount(model->index(0, 0)), 2);
        QCOMPARE(model->index(0, 0, model->index(0, 0)).data().toString(), QStringLiteral("d.xyz"));
        QCOMPARE(model->index(0, 0, model->index(0, 0)).data(Qt::ToolTipRole).toString(),
                 QDir::toNativeSeparators(at("d.xyz")));
        QCOMPARE(model->rowCount(model->index(1, 0)), 1);
        details->close();

        // One reason is all in the line: no link.
        m_duo->select({QStringLiteral("звіт.xyz"), QStringLiteral("b.txt")});
        QTest::keyClick(m_duo->view(), Qt::Key_Return);
        QCOMPARE(m_duo->opened(2).size(), 6);
        QCOMPARE(message->shownText(), lastText());
        QVERIFY(!message->detailsLink()->isVisibleTo(message));
    }

    // --- The window

    void keyboardAtTheStart()
    {
        QCOMPARE(m_duo->window.focusWidget(), m_duo->view());
        QCOMPARE(m_duo->state.activePane(), PaneSide::Left);
    }

    // --- New file by its name (task 034)

    void newFileByItsName()
    {
        const QString name = FileActionTexts::newItemName(FileAction::NewFile);
        QCOMPARE(name, QStringLiteral("New file.txt"));
        QTest::keyClick(m_duo->view(), Qt::Key_F7, Qt::ShiftModifier);
        RenameEditor *editor = newFileEditor();
        QVERIFY(editor);
        QCOMPARE(editor->text(), name);
        QCOMPARE(editor->selectedText(), QStringLiteral("New file")); // without ".txt"
        QVERIFY(!QFile::exists(at("") + name)); // nothing on disk before Enter
        QCOMPARE(m_duo->model()->rowCount(), 5);
        editor->insert(QStringLiteral("нотатки")); // keyClicks types ASCII only
        QCOMPARE(editor->text(), QStringLiteral("нотатки.txt"));
        QTest::keyClick(editor, Qt::Key_Return);
        QVERIFY(QFile::exists(at("нотатки.txt")));
        QVERIFY(!m_duo->pane()->renameEditor());
        QVERIFY(!m_duo->pane()->listView()->placeholderRow());
        QCOMPARE(m_duo->window.statusMessage()->shownText(), FileActionTexts::created(QStringLiteral("нотатки.txt"), false));
        QCOMPARE(m_duo->actions.history().undoSteps().size(), 1);
        QCOMPARE(m_duo->opened(0), QStringList()); // created, not opened
        QTRY_COMPARE_WITH_TIMEOUT(m_duo->focused(), QStringLiteral("нотатки.txt"), kWaitMs);
        // One Ctrl+Z step removes it.
        m_duo->window.runHistoryAction(HistoryAction::Undo);
        QTRY_VERIFY_WITH_TIMEOUT(!QFile::exists(at("нотатки.txt")), kWaitMs);
    }

    void shiftF4EscapeAndLeaving()
    {
        const QStringList before = files();
        QTest::keyClick(m_duo->view(), Qt::Key_F4, Qt::ShiftModifier);
        RenameEditor *editor = newFileEditor();
        QVERIFY(editor);
        QTest::keyClicks(editor, QStringLiteral("x"));
        QTest::keyClick(editor, Qt::Key_Escape);
        QVERIFY(!m_duo->pane()->renameEditor());
        QTRY_VERIFY_WITH_TIMEOUT(!m_duo->pane()->listView()->placeholderRow(), kWaitMs);
        QCOMPARE(files(), before);
        // Leaving the editor (a click elsewhere, another command) creates nothing either.
        m_duo->window.runFileAction(FileAction::NewFile);
        QVERIFY(newFileEditor());
        m_duo->pane()->finishRename();
        QVERIFY(!m_duo->pane()->renameEditor());
        QCOMPARE(files(), before);
        QCOMPARE(m_duo->actions.history().undoSteps().size(), 0);
    }

    void newFileExtensionAsTyped_data()
    {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QString>("made");
        QTest::newRow("another extension") << QStringLiteral("report.md") << QStringLiteral("report.md");
        QTest::newRow("csv") << QStringLiteral("list.csv") << QStringLiteral("list.csv");
        QTest::newRow(".txt deleted") << QStringLiteral("plain") << QStringLiteral("plain");
    }
    void newFileExtensionAsTyped()
    {
        QFETCH(QString, typed);
        QFETCH(QString, made);
        m_duo->window.runFileAction(FileAction::NewFile);
        RenameEditor *editor = newFileEditor();
        QVERIFY(editor);
        editor->selectAll();
        QTest::keyClicks(editor, typed);
        QTest::keyClick(editor, Qt::Key_Return);
        QVERIFY(QFileInfo(at("") + made).isFile());
        QVERIFY(!QFile::exists(at("") + made + QStringLiteral(".txt")));
        QTRY_COMPARE_WITH_TIMEOUT(m_duo->focused(), made, kWaitMs);
    }

    void newFileRefusedNames()
    {
        const QStringList before = files();
        m_duo->window.runFileAction(FileAction::NewFile);
        RenameEditor *editor = newFileEditor();
        QVERIFY(editor);
        QStringList bad{QStringLiteral("a/b.txt"), QStringLiteral("a\\b.txt"), QStringLiteral("   ")};
        if (duo::tests::isWindows())
            bad << QStringLiteral("name.");
        for (const QString &name : std::as_const(bad)) {
            editor->setText(name);
            QVERIFY2(!editor->error().isEmpty(), qPrintable(name));
            QTest::keyClick(editor, Qt::Key_Return);
            QCOMPARE(m_duo->pane()->renameEditor(), editor); // stays open
        }
        editor->setText(QStringLiteral("a/b.txt"));
        QCOMPARE(editor->error(), FileActionTexts::nameProblem({NameProblem::PathSeparator}));
        QTest::keyClick(editor, Qt::Key_Escape);
        QCOMPARE(files(), before);
    }

    void newFileTakenNames()
    {
        // The first name untouched: "(2)" before the extension.
        QVERIFY(write(at("New file.txt")));
        m_duo->window.runFileAction(FileAction::NewFile);
        RenameEditor *editor = newFileEditor();
        QVERIFY(editor);
        QVERIFY(editor->error().isEmpty());
        QTest::keyClick(editor, Qt::Key_Return);
        QVERIFY(QFile::exists(at("New file (2).txt")));
        // A typed name that is taken: nothing created, the editor stays with the reason.
        const QStringList before = files();
        m_duo->window.runFileAction(FileAction::NewFile);
        editor = newFileEditor();
        QVERIFY(editor);
        editor->selectAll();
        QTest::keyClicks(editor, QStringLiteral("a.txt"));
        QCOMPARE(editor->error(), FileActionTexts::alreadyExists(QStringLiteral("a.txt")));
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(m_duo->pane()->renameEditor(), editor);
        QCOMPARE(editor->error(), QStringLiteral("“a.txt” already exists in this folder"));
        QCOMPARE(files(), before);
        QTest::keyClick(editor, Qt::Key_Escape);
    }

    void newHiddenFile()
    {
        m_duo->window.runFileAction(FileAction::NewFile);
        RenameEditor *editor = newFileEditor();
        QVERIFY(editor);
        editor->selectAll();
        QTest::keyClicks(editor, QStringLiteral(".gitignore"));
        QTest::keyClick(editor, Qt::Key_Return);
        QVERIFY(QFileInfo(at(".gitignore")).isFile());
        // Hidden on Linux and macOS (hidden files are not shown); an ordinary file on Windows.
        QCOMPARE(m_duo->window.statusMessage()->shownText(),
                 duo::tests::isWindows() ? FileActionTexts::created(QStringLiteral(".gitignore"), false)
                                         : QStringLiteral("Created the file “.gitignore”: it is hidden"));
    }

    void newFileFromTemplate()
    {
        const QString templates = m_dir->filePath(QStringLiteral("templates"));
        QVERIFY(QDir().mkpath(templates));
        QFile model(templates + QStringLiteral("/empty.docx"));
        QVERIFY(model.open(QIODevice::WriteOnly) && model.write("PK\x05\x06 template") > 0);
        model.close();
        m_duo->actions.setFileTemplates(platform::createFolderTemplates(templates));
        m_duo->window.runFileAction(FileAction::NewFile);
        RenameEditor *editor = newFileEditor();
        QVERIFY(editor);
        editor->selectAll();
        QTest::keyClicks(editor, QStringLiteral("test.docx"));
        QTest::keyClick(editor, Qt::Key_Return);
        QCOMPARE(QFileInfo(at("test.docx")).size(), QFileInfo(model.fileName()).size());
    }

    void newFileInIcons()
    {
        m_duo->state.setActiveTabViewMode(PaneSide::Left, ViewMode::Icons);
        QTRY_VERIFY_WITH_TIMEOUT(m_duo->pane()->currentView() == m_duo->pane()->iconView(), kWaitMs);
        m_duo->window.runFileAction(FileAction::NewFile);
        RenameEditor *editor = newFileEditor();
        QVERIFY(editor);
        QVERIFY(m_duo->pane()->iconView()->placeholderRow());
        QTest::keyClicks(editor, QStringLiteral("icons"));
        QTest::keyClick(editor, Qt::Key_Return);
        QVERIFY(QFile::exists(at("icons.txt")));
        QTRY_VERIFY_WITH_TIMEOUT(!m_duo->pane()->iconView()->placeholderRow(), kWaitMs);
    }

    void theMenu()
    {
        QStringList texts;
        for (const QAction *action : m_duo->window.mainMenu()->actions()) {
            QVERIFY(!action->menu() || action->text() != QStringLiteral("New file")); // the old submenu is gone
            texts << action->text();
        }
        const auto withKey = [](const char *text, FileAction action) {
            return QString::fromUtf8(text) + QLatin1Char('\t') + fileShortcutText(action);
        };
        QVERIFY(texts.contains(withKey("New file", FileAction::NewFile)));
        QVERIFY(texts.contains(withKey("Rename", FileAction::Rename)));
        const qsizetype rename = texts.indexOf(withKey("Rename", FileAction::Rename));
        QCOMPARE(texts.indexOf(withKey("Change extension", FileAction::ChangeExtension)), rename + 1);
    }

    // --- Change the extension (task 034)

    void changeExtension()
    {
        m_duo->select({QStringLiteral("a.txt")});
        QTest::keyClick(m_duo->view(), Qt::Key_F2, Qt::ShiftModifier);
        RenameEditor *editor = m_duo->pane()->renameEditor();
        QVERIFY(editor);
        QCOMPARE(editor->text(), QStringLiteral("a.txt"));
        QCOMPARE(editor->selectedText(), QStringLiteral("txt"));
        QTest::keyClicks(editor, QStringLiteral("md"));
        QTest::keyClick(editor, Qt::Key_Return);
        QVERIFY(QFile::exists(at("a.md")) && !QFile::exists(at("a.txt")));
        QCOMPARE(m_duo->window.focusWidget(), m_duo->view()); // the keyboard is back in the list
        QCOMPARE(m_duo->window.statusMessage()->shownText(), QStringLiteral("Renamed “a.txt” to “a.md”"));
        m_duo->window.runHistoryAction(HistoryAction::Undo); // the old extension comes back
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(at("a.txt")) && !QFile::exists(at("a.md")), kWaitMs);
    }

    void whatIsSelected_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("folder");
        QTest::addColumn<QString>("selected");
        QTest::addColumn<int>("cursor");
        QTest::newRow("tar.gz") << QStringLiteral("archive.tar.gz") << false << QStringLiteral("gz") << 14;
        QTest::newRow(".gitignore") << QStringLiteral(".gitignore") << false << QString() << 10;
        QTest::newRow("no extension") << QStringLiteral("README") << false << QString() << 6;
        QTest::newRow("a folder: as F2") << QStringLiteral("folder.d") << true << QStringLiteral("folder.d") << 8;
    }
    void whatIsSelected()
    {
        QFETCH(QString, name);
        QFETCH(bool, folder);
        QFETCH(QString, selected);
        QFETCH(int, cursor);
        QVERIFY(folder ? QDir().mkpath(at("") + name) : write(at("") + name));
        m_duo->settings.setShowHidden(true);
        QTRY_VERIFY_WITH_TIMEOUT(m_duo->model()->rowCount() == 6, kWaitMs);
        m_duo->select({name});
        m_duo->window.runFileAction(FileAction::ChangeExtension);
        RenameEditor *editor = m_duo->pane()->renameEditor();
        QVERIFY(editor);
        QCOMPARE(editor->text(), name);
        QCOMPARE(editor->selectedText(), selected);
        QCOMPARE(editor->cursorPosition(), cursor);
        QTest::keyClick(editor, Qt::Key_Escape); // changes nothing
        QVERIFY(!m_duo->pane()->renameEditor());
        QVERIFY(QFileInfo::exists(at("") + name));
    }

    // Several selected: the item under the cursor only.
    void severalSelected()
    {
        m_duo->select({QStringLiteral("a.txt"), QStringLiteral("b.txt")}); // b.txt has the cursor? the first one
        m_duo->window.runFileAction(FileAction::ChangeExtension);
        RenameEditor *editor = m_duo->pane()->renameEditor();
        QVERIFY(editor);
        QCOMPARE(editor->text(), m_duo->focused());
        QTest::keyClick(editor, Qt::Key_Escape);
    }

    // "photo.JPG" to "photo.jpg": also where the disk ignores case (Windows, macOS).
    void caseOnlyChange()
    {
        QVERIFY(write(at("photo.JPG")));
        QTRY_VERIFY_WITH_TIMEOUT(m_duo->model()->rowCount() == 6, kWaitMs);
        m_duo->select({QStringLiteral("photo.JPG")});
        m_duo->window.runFileAction(FileAction::ChangeExtension);
        RenameEditor *editor = m_duo->pane()->renameEditor();
        QVERIFY(editor);
        QCOMPARE(editor->selectedText(), QStringLiteral("JPG"));
        QTest::keyClicks(editor, QStringLiteral("jpg"));
        QVERIFY2(editor->error().isEmpty(), qPrintable(editor->error()));
        QTest::keyClick(editor, Qt::Key_Return);
        QVERIFY(!m_duo->pane()->renameEditor());
        QVERIFY(QDir(m_work).entryList(QDir::Files).contains(QStringLiteral("photo.jpg")));
        QVERIFY(!QDir(m_work).entryList(QDir::Files).contains(QStringLiteral("photo.JPG")));
        // And back with F2, the whole name typed.
        m_duo->select({QStringLiteral("photo.jpg")});
        QTRY_COMPARE_WITH_TIMEOUT(m_duo->focused(), QStringLiteral("photo.jpg"), kWaitMs);
        m_duo->window.runFileAction(FileAction::Rename);
        editor = m_duo->pane()->renameEditor();
        QVERIFY(editor);
        editor->selectAll();
        QTest::keyClicks(editor, QStringLiteral("Photo.jpg"));
        QTest::keyClick(editor, Qt::Key_Return);
        QVERIFY(QDir(m_work).entryList(QDir::Files).contains(QStringLiteral("Photo.jpg")));
    }

    // A slow click on the extension in the "Ext" column: the extension selected. Not with Ctrl, not a
    // double click.
    void slowClickOnTheExtension()
    {
        FileListView *table = m_duo->pane()->listView();
        m_duo->select({QStringLiteral("b.txt")});
        table->setFocus();
        QTest::qWait(QApplication::doubleClickInterval() + 50);
        const QModelIndex current = table->currentIndex();
        const QRect ext = table->extTextRect(current);
        QVERIFY(!ext.isEmpty());
        QVERIFY(!table->extTextRect(current).intersects(table->nameTextRect(current)));
        // With Ctrl: no editor.
        QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::ControlModifier, ext.center());
        QTest::qWait(QApplication::doubleClickInterval() + 100);
        QVERIFY(!m_duo->pane()->renameEditor());
        m_duo->select({QStringLiteral("b.txt")});
        QTest::qWait(QApplication::doubleClickInterval() + 50);
        // A double click: no editor (it opens the file).
        QTest::mouseDClick(table->viewport(), Qt::LeftButton, {}, ext.center());
        QTest::qWait(QApplication::doubleClickInterval() + 100);
        QVERIFY(!m_duo->pane()->renameEditor());
        QTest::qWait(QApplication::doubleClickInterval() + 50);
        // The slow click.
        QTest::mouseClick(table->viewport(), Qt::LeftButton, {}, table->extTextRect(table->currentIndex()).center());
        QTRY_VERIFY_WITH_TIMEOUT(m_duo->pane()->renameEditor(), kWaitMs);
        QCOMPARE(m_duo->pane()->renameEditor()->text(), QStringLiteral("b.txt"));
        QCOMPARE(m_duo->pane()->renameEditor()->selectedText(), QStringLiteral("txt"));
        QTest::keyClick(m_duo->pane()->renameEditor(), Qt::Key_Escape);
    }

    void noFolderToCreateIn()
    {
        m_duo->pane()->openFolder(at("not there"));
        QTRY_COMPARE_WITH_TIMEOUT(m_duo->leftList.status(), PaneList::Status::Unavailable, kWaitMs);
        m_duo->window.runFileAction(FileAction::NewFile);
        QCOMPARE(m_duo->window.statusMessage()->shownText(),
                 FileActionTexts::notCreated(FileActionTexts::noFolderReason(PaneList::Status::Unavailable), false));
    }

private:
    // The editor of a new file in its placeholder row (task 034).
    RenameEditor *newFileEditor()
    {
        if (!QTest::qWaitFor([this] { return m_duo->pane()->renameEditor() != nullptr; }, kWaitMs))
            return nullptr;
        RenameEditor *editor = m_duo->pane()->renameEditor();
        return editor->parentWidget()->objectName() == QLatin1String("placeholderRow") ? editor : nullptr;
    }
    QStringList files() const { return QDir(m_work).entryList(QDir::Files | QDir::Hidden, QDir::Name); }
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
