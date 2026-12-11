// Task 026: files and paths on the clipboard, without a real one (a fake SystemClipboard), so it runs
// the same on a machine that has none.

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QtEndian>

#include <memory>

#include "duo/core/actions/file_clipboard.h"
#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/navigation/pane_navigator.h"
#include "duo/core/platform/clipboard_files.h"
#include "duo/core/transfers/transfer_queue.h"
#include "test_support.h"

using namespace duo::core;
using namespace duo::core::platform;
using State = PasteResult::State;

namespace {

constexpr int kWaitMs = 20000;

const QString kDropEffect = QStringLiteral("application/x-qt-windows-mime;value=\"Preferred DropEffect\"");
const QString kGnome = QStringLiteral("x-special/gnome-copied-files");
const QString kKde = QStringLiteral("application/x-kde-cutselection");
const QString kUriList = QStringLiteral("text/uri-list");

// An absolute path of this OS, and its URL as text.
QString at(const QString &rest)
{
    return (duo::tests::isWindows() ? QStringLiteral("C:/") : QStringLiteral("/")) + rest;
}
QByteArray url(const QString &rest)
{
    return QUrl::fromLocalFile(at(rest)).toEncoded();
}

// A DROPFILES block as Explorer makes it.
QByteArray windowsList(const QStringList &paths)
{
    QByteArray block(20, '\0');
    qToLittleEndian<quint32>(20, block.data());
    qToLittleEndian<quint32>(1, block.data() + 16);
    QString names;
    for (const QString &path : paths)
        names += QString(path).replace(QLatin1Char('/'), QLatin1Char('\\')) + QChar(u'\0');
    names += QChar(u'\0');
    QByteArray text(names.size() * 2, '\0');
    qToLittleEndian<char16_t>(names.utf16(), names.size(), text.data());
    return block + text;
}

class FakeClipboard : public SystemClipboard
{
public:
    const QMimeData *data() const override { return m_data.get(); }
    void setData(std::unique_ptr<QMimeData> data) override
    {
        if (!busy)
            m_data = std::move(data);
    }
    void clear() override { m_data = std::make_unique<QMimeData>(); }

    bool busy = false;

private:
    std::unique_ptr<QMimeData> m_data;
};

Workspace workspaceWith(const QString &left, const QString &right)
{
    const auto pane = [](const QString &path) {
        TabSet set;
        set.tabs.push_back(Tab(FolderTarget{path}));
        PaneState state;
        state.tabSets.push_back(std::move(set));
        return state;
    };
    Workspace workspace;
    workspace.left = pane(left);
    workspace.right = pane(right);
    return workspace;
}

// Two panes on the folders "a" (1.txt, 2.txt, 3.txt) and "b" (empty).
struct Desk
{
    Desk()
        : a(make("a"))
        , b(make("b"))
        , state(workspaceWith(a, b))
        , registry(FolderSourceRegistry::withBuiltInProviders())
        , left(state, PaneSide::Left, settings, registry)
        , right(state, PaneSide::Right, settings, registry)
        , files(clipboard, queue)
    {
        files.addPane(&left);
        files.addPane(&right);
    }

    QString make(const char *name)
    {
        const QString folder = QDir(dir.path()).filePath(QLatin1String(name));
        QDir().mkpath(folder);
        if (QLatin1String(name) == QLatin1String("a")) {
            for (const char *file : {"1.txt", "2.txt", "3.txt"})
                write(QDir(folder).filePath(QLatin1String(file)));
        }
        return folder;
    }
    static void write(const QString &path)
    {
        QFile file(path);
        if (file.open(QIODevice::WriteOnly))
            file.write(path.toUtf8());
    }
    static QString names(const QString &folder)
    {
        return QDir(folder).entryList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Name).join(QLatin1Char(' '));
    }
    static QString cutRows(PaneList &list)
    {
        QStringList cut;
        for (int row = 0; row < list.model()->rowCount(); ++row) {
            if (list.model()->isRowCut(row))
                cut << list.model()->itemAt(row).name;
        }
        return cut.join(QLatin1Char(' '));
    }
    bool ready() { return left.model()->rowCount() == 3 && right.status() == PaneList::Status::Ready; }

    QTemporaryDir dir;
    QString a;
    QString b;
    WindowLayoutState state;
    ListSettings settings;
    FolderSourceRegistry registry;
    PaneList left;
    PaneList right;
    TransferQueue queue;
    FakeClipboard clipboard;
    FileClipboard files;
};

#define DESK(desk)                                                                                 \
    Desk desk;                                                                                     \
    QTRY_VERIFY_WITH_TIMEOUT(desk.ready(), kWaitMs)

const QStringList kTwo{QStringLiteral("1.txt"), QStringLiteral("2.txt")};

} // namespace

class TestClipboard : public QObject
{
    Q_OBJECT

private slots:
    void written_data()
    {
        QTest::addColumn<PlatformOs>("os");
        QTest::addColumn<bool>("cut");
        for (const PlatformOs os : {PlatformOs::Windows, PlatformOs::Linux, PlatformOs::MacOS}) {
            QTest::addRow("%s copy", qPrintable(osName(os))) << os << false;
            QTest::addRow("%s cut", qPrintable(osName(os))) << os << true;
        }
    }
    void written()
    {
        QFETCH(PlatformOs, os);
        QFETCH(bool, cut);
        const QStringList paths{at(QStringLiteral("d/звіт 1.txt")), at(QStringLiteral("d/b#%.txt"))};
        const auto data = makeClipboardFiles({paths, cut}, os);
        QCOMPARE(data->urls(), (QList<QUrl>{QUrl::fromLocalFile(paths[0]), QUrl::fromLocalFile(paths[1])}));
        QVERIFY(data->hasFormat(kUriList));

        QCOMPARE(data->hasFormat(kDropEffect), os == PlatformOs::Windows);
        if (os == PlatformOs::Windows)
            QCOMPARE(data->data(kDropEffect), QByteArray(cut ? "\x02\0\0\0" : "\x01\0\0\0", 4));
        QCOMPARE(data->hasFormat(kGnome), os == PlatformOs::Linux);
        QCOMPARE(data->hasFormat(kKde), os == PlatformOs::Linux);
        if (os == PlatformOs::Linux) {
            QCOMPARE(data->data(kGnome), QByteArray(cut ? "cut\n" : "copy\n") + url(QStringLiteral("d/звіт 1.txt"))
                                             + '\n' + url(QStringLiteral("d/b#%.txt")));
            QCOMPARE(data->data(kKde), QByteArray(cut ? "1" : "0"));
        }
        if (os == PlatformOs::MacOS && !cut)
            QCOMPARE(data->formats(), QStringList{kUriList}); // what Finder needs and nothing else

        const ClipboardFiles own = readClipboardFiles(*data, os);
        QCOMPARE(own.paths, paths);
        QCOMPARE(own.cut, cut);
        QMimeData other; // as another program gets it: the formats, not the object
        for (const QString &format : data->formats())
            other.setData(format, data->data(format));
        const ClipboardFiles back = readClipboardFiles(other, os);
        QCOMPARE(back.paths, paths);
        QCOMPARE(back.cut, cut);
    }

    // Data as the file managers of the systems make it.
    void readFromOthers_data()
    {
        QTest::addColumn<PlatformOs>("os");
        QTest::addColumn<QByteArray>("uris");
        QTest::addColumn<QString>("format");
        QTest::addColumn<QByteArray>("value");
        QTest::addColumn<bool>("cut");
        const QByteArray file = url(QStringLiteral("d/a b.txt"));
        const QByteArray folder = url(QStringLiteral("d/sub"));
        const QByteArray uris = file + "\r\n" + folder + "\r\n";
        const QByteArray copyLines = QByteArray("copy\n") + file + '\n' + folder;
        const QByteArray cutLines = QByteArray("cut\n") + file + '\n' + folder;
        const QByteArray finder = file + "\r\n" + folder + "/\r\n";
        const PlatformOs win = PlatformOs::Windows;
        const PlatformOs lin = PlatformOs::Linux;
        QTest::newRow("Explorer copy") << win << uris << kDropEffect << QByteArray("\x05\0\0\0", 4) << false;
        QTest::newRow("Explorer cut") << win << uris << kDropEffect << QByteArray("\x02\0\0\0", 4) << true;
        QTest::newRow("a longer block") << win << uris << kDropEffect << QByteArray("\x02\0\0\0\0\0\0\0", 8) << true;
        QTest::newRow("a broken block") << win << uris << kDropEffect << QByteArray("\x02", 1) << false;
        QTest::newRow("no effect given") << win << uris << QString() << QByteArray() << false;
        QTest::newRow("GNOME Files copy") << lin << uris << kGnome << copyLines << false;
        QTest::newRow("GNOME Files cut") << lin << uris << kGnome << cutLines << true;
        QTest::newRow("GNOME cut without a uri-list") << lin << QByteArray() << kGnome << cutLines << true;
        QTest::newRow("Dolphin copy") << lin << uris << kKde << QByteArray("0") << false;
        QTest::newRow("Dolphin cut") << lin << uris << kKde << QByteArray("1") << true;
        QTest::newRow("Finder copy") << PlatformOs::MacOS << finder << QString() << QByteArray() << false;
    }
    void readFromOthers()
    {
        QFETCH(PlatformOs, os);
        QFETCH(QByteArray, uris);
        QFETCH(QString, format);
        QFETCH(QByteArray, value);
        QFETCH(bool, cut);
        QMimeData data;
        if (!uris.isEmpty())
            data.setData(kUriList, uris);
        if (!format.isEmpty())
            data.setData(format, value);
        const ClipboardFiles files = readClipboardFiles(data, os);
        QCOMPARE(files.paths, (QStringList{at(QStringLiteral("d/a b.txt")), at(QStringLiteral("d/sub"))}));
        QCOMPARE(files.cut, cut);
    }

    void notFiles()
    {
        QMimeData data;
        data.setText(at(QStringLiteral("d/a.txt")));
        QVERIFY(readClipboardFiles(data).isEmpty());
        data.setUrls({QUrl(QStringLiteral("https://example.com/a.txt")), QUrl::fromLocalFile(at(QString()))});
        QVERIFY(readClipboardFiles(data).isEmpty()); // a web page; a whole drive
        const QUrl file = QUrl::fromLocalFile(at(QStringLiteral("a.txt")));
        data.setUrls({file, file});
        QCOMPARE(readClipboardFiles(data).paths, QStringList{at(QStringLiteral("a.txt"))}); // once
    }

    void copyAs()
    {
        const QStringList paths{at(QStringLiteral("Мої файли/a b.txt")), at(QStringLiteral("Мої файли/sub"))};
        const QString first = duo::tests::isWindows() ? QStringLiteral("C:\\Мої файли\\a b.txt")
                                                      : QStringLiteral("/Мої файли/a b.txt");
        const QString second = duo::tests::isWindows() ? QStringLiteral("C:\\Мої файли\\sub")
                                                       : QStringLiteral("/Мої файли/sub");
        QCOMPARE(copyAsText(CopyAs::Name, paths), QStringLiteral("a b.txt\nsub"));
        QCOMPARE(copyAsText(CopyAs::FullPath, paths), first + QLatin1Char('\n') + second);
        QCOMPARE(copyAsText(CopyAs::QuotedPath, paths), QStringLiteral("\"%1\"\n\"%2\"").arg(first, second));
        QCOMPARE(copyAsText(CopyAs::FullPath, {paths.first()}), first);
        // What a Unix shell would read inside the quotes.
        QCOMPARE(quotedPath(QStringLiteral("/a \"b\" $c `d` \\e"), PlatformOs::Linux),
                 QStringLiteral("\"/a \\\"b\\\" \\$c \\`d\\` \\\\e\""));
        QCOMPARE(quotedPath(QStringLiteral("C:\\a $b"), PlatformOs::Windows), QStringLiteral("\"C:\\a $b\""));
    }

    void copyAndPaste()
    {
        DESK(s);
        QVERIFY(!s.files.hasFiles());
        QCOMPARE(s.files.paste(s.b).state, State::NoFiles);
        QVERIFY(s.files.putFiles(s.a, kTwo, false));
        QVERIFY(s.files.hasFiles());
        QCOMPARE(s.cutRows(s.left), QString());
        QCOMPARE(s.files.paste(QString()).state, State::NoFolder);
        QCOMPARE(s.files.paste(s.b).state, State::Started);
        QCOMPARE(s.files.paste(s.b).state, State::AlreadyQueued);
        QTRY_VERIFY_WITH_TIMEOUT(!s.queue.hasActiveTasks(), kWaitMs);
        QCOMPARE(s.names(s.b), QStringLiteral("1.txt 2.txt"));
        QCOMPARE(s.names(s.a), QStringLiteral("1.txt 2.txt 3.txt"));
        QVERIFY(s.files.hasFiles()); // a copy can be pasted again
        QVERIFY(s.files.putText(QStringLiteral("text")));
        QCOMPARE(s.files.paste(s.b).state, State::NoFiles);
    }

    // What the pane knows about the files goes to the task, so nothing looks at them (task 029).
    void pasteKnowsTheFolders()
    {
        DESK(s);
        QStringList names;
        QList<QUrl> urls;
        for (int i = 0; i < 200; ++i) {
            names << QStringLiteral("not there %1").arg(i);
            urls << QUrl::fromLocalFile(QDir(s.a).filePath(names.last()));
        }
        QVERIFY(s.files.putFiles(s.a, names, false, 7));
        QCOMPARE(s.files.paste(s.b).state, State::Started);
        const TransferTaskInfo own = s.queue.tasks().constLast();
        QVERIFY(own.kindsKnown);
        QCOMPARE(own.folderCount, 7);
        QCOMPARE(own.fileCount, 193);
        s.queue.cancelAllAndWait();

        auto data = std::make_unique<QMimeData>(); // of another program
        data->setUrls(urls);
        s.clipboard.setData(std::move(data));
        QCOMPARE(s.files.paste(s.b).state, State::Started);
        const TransferTaskInfo other = s.queue.tasks().constLast();
        QVERIFY(!other.kindsKnown);
        QCOMPARE(other.fileCount, 200);
        QCOMPARE(other.items.size(), 200);
        s.queue.cancelAllAndWait();
    }

    // A long list of another program is read on another thread, the window goes on (task 033).
    void longListIsReadAside()
    {
        if (!duo::tests::isWindows())
            QSKIP("The list of the system (CF_HDROP) is Windows' own; elsewhere the URLs are read on the spot.");
        DESK(s);
        QStringList paths;
        for (int i = 0; i < 3000; ++i)
            paths << QDir(s.a).filePath(QStringLiteral("not there %1").arg(i));
        QVERIFY(windowsList(paths).size() >= FileClipboard::kReadAsideBytes);
        const auto put = [&](bool cut) {
            auto data = std::make_unique<QMimeData>();
            data->setData(QLatin1String(kWindowsFileList), windowsList(paths));
            QByteArray effect(4, '\0');
            qToLittleEndian<quint32>(cut ? 2 : 1, effect.data());
            data->setData(kDropEffect, effect);
            s.clipboard.setData(std::move(data));
        };
        QList<PasteResult> pasted;
        QObject::connect(&s.files, &FileClipboard::pasted, &s.files,
                         [&pasted](const PasteResult &result) { pasted << result; });

        put(false);
        PasteResult result = s.files.paste(s.b);
        QCOMPARE(result.state, State::Reading);
        QVERIFY(!result.cut);
        QTRY_COMPARE_WITH_TIMEOUT(pasted.size(), 1, kWaitMs);
        QCOMPARE(pasted.last().state, State::Started);
        QCOMPARE(s.queue.tasks().constLast().kind, TransferKind::Copy);
        QCOMPARE(s.queue.tasks().constLast().items.size(), 3000);
        QVERIFY(s.files.hasFiles()); // a copy can be pasted again
        s.queue.cancelAllAndWait();

        put(true);
        result = s.files.paste(s.b);
        QCOMPARE(result.state, State::Reading);
        QVERIFY(result.cut);
        QTRY_COMPARE_WITH_TIMEOUT(pasted.size(), 2, kWaitMs);
        QCOMPARE(pasted.last().state, State::Started);
        QCOMPARE(s.queue.tasks().constLast().kind, TransferKind::Move);
        QVERIFY(!s.files.hasFiles()); // as after any paste of a cut
        s.queue.cancelAllAndWait();

        // The clipboard got something else while the names were read: that stays.
        put(true);
        QCOMPARE(s.files.paste(s.b).state, State::Reading);
        QVERIFY(s.files.putText(QStringLiteral("text")));
        QTRY_COMPARE_WITH_TIMEOUT(pasted.size(), 3, kWaitMs);
        QCOMPARE(pasted.last().state, State::Started);
        QCOMPARE(s.clipboard.data()->text(), QStringLiteral("text"));
        s.queue.cancelAllAndWait();

        // A short list is read on the spot, as before.
        paths = paths.mid(0, 10);
        put(false);
        QCOMPARE(s.files.paste(s.b).state, State::Started);
        s.queue.cancelAllAndWait();
        QCOMPARE(pasted.size(), 3);
    }

    void cutAndPaste()
    {
        DESK(s);
        QVERIFY(s.files.putFiles(s.a, kTwo, true));
        QCOMPARE(s.cutRows(s.left), QStringLiteral("1.txt 2.txt"));
        QCOMPARE(s.cutRows(s.right), QString());
        QCOMPARE(s.names(s.a), QStringLiteral("1.txt 2.txt 3.txt")); // nothing moves yet
        const PasteResult result = s.files.paste(s.b);
        QCOMPARE(result.state, State::Started);
        QVERIFY(result.cut);
        QVERIFY(!s.files.hasFiles()); // the clipboard is empty
        QCOMPARE(s.cutRows(s.left), QString());
        QTRY_VERIFY_WITH_TIMEOUT(!s.queue.hasActiveTasks(), kWaitMs);
        QCOMPARE(s.names(s.a), QStringLiteral("3.txt"));
        QCOMPARE(s.names(s.b), QStringLiteral("1.txt 2.txt"));
        QCOMPARE(s.files.paste(s.a).state, State::NoFiles);
    }

    void sameFolder()
    {
        DESK(s);
        // One copy asks for its name; several get their numbers.
        QVERIFY(s.files.putFiles(s.a, {QStringLiteral("1.txt")}, false));
        const PasteResult one = s.files.paste(s.a);
        QCOMPARE(one.state, State::AskName);
        QCOMPARE(one.source, QDir(s.a).filePath(QStringLiteral("1.txt")));
        QVERIFY(s.queue.tasks().isEmpty());
        QVERIFY(s.files.putFiles(s.a, kTwo, false));
        QCOMPARE(s.files.paste(s.a).state, State::Started);
        QTRY_VERIFY_WITH_TIMEOUT(!s.queue.hasActiveTasks(), kWaitMs);
        const QString after = s.names(s.a);
        for (const char *name : {"1 (2).txt", "2 (2).txt"})
            QVERIFY2(after.contains(QLatin1String(name)), qPrintable(after));
        // A cut does nothing and stays cut.
        QVERIFY(s.files.putFiles(s.a, kTwo, true));
        QCOMPARE(s.files.paste(s.a).state, State::SameFolder);
        QCOMPARE(s.names(s.a), after);
        QCOMPARE(s.cutRows(s.left), QStringLiteral("1.txt 2.txt"));
        QVERIFY(s.files.hasFiles());
    }

    // Another program may give files of several folders, some from this one.
    void severalFolders()
    {
        DESK(s);
        const QString x = QDir(s.b).filePath(QStringLiteral("x.txt"));
        s.write(x);
        s.clipboard.setData(makeClipboardFiles({{QDir(s.a).filePath(QStringLiteral("1.txt")), x}, false}));
        QCOMPARE(s.files.paste(s.b).state, State::Started);
        QTRY_VERIFY_WITH_TIMEOUT(!s.queue.hasActiveTasks(), kWaitMs);
        QStringList now = QDir(s.b).entryList(QDir::Files);
        QCOMPARE(now.size(), 3);
        QVERIFY(now.contains(QStringLiteral("1.txt")) && now.contains(QStringLiteral("x (2).txt")));
        s.clipboard.setData(makeClipboardFiles({{QDir(s.a).filePath(QStringLiteral("2.txt")), x}, true}));
        QCOMPARE(s.files.paste(s.b).state, State::Started);
        QTRY_VERIFY_WITH_TIMEOUT(!s.queue.hasActiveTasks(), kWaitMs);
        now = QDir(s.b).entryList(QDir::Files);
        QCOMPARE(now.size(), 4);
        QVERIFY(now.contains(QStringLiteral("2.txt")) && now.contains(QStringLiteral("x.txt")));
        QCOMPARE(s.names(s.a), QStringLiteral("1.txt 3.txt"));
    }

    void cutEnds()
    {
        DESK(s);
        // The clipboard changed: another program, or text copied in DUO.
        QVERIFY(s.files.putFiles(s.a, kTwo, true));
        s.files.followClipboard(); // the news of the cut itself
        QCOMPARE(s.cutRows(s.left), QStringLiteral("1.txt 2.txt"));
        s.clipboard.setData(std::make_unique<QMimeData>());
        s.files.followClipboard();
        QCOMPARE(s.cutRows(s.left), QString());
        QVERIFY(s.files.putFiles(s.a, kTwo, true));
        QVERIFY(s.files.putText(QStringLiteral("text")));
        QCOMPARE(s.cutRows(s.left), QString());
        // Another cut, and a copy of the same files.
        QVERIFY(s.files.putFiles(s.a, kTwo, true));
        QVERIFY(s.files.putFiles(s.a, {QStringLiteral("3.txt")}, true));
        QCOMPARE(s.cutRows(s.left), QStringLiteral("3.txt"));
        QVERIFY(s.files.putFiles(s.a, {QStringLiteral("3.txt")}, false));
        QCOMPARE(s.cutRows(s.left), QString());
        // Esc, only where the files are; then Ctrl+V moves nothing.
        QVERIFY(s.files.putFiles(s.a, kTwo, true));
        s.files.cancelCut(s.b);
        QCOMPARE(s.cutRows(s.left), QStringLiteral("1.txt 2.txt"));
        s.files.cancelCut(s.a);
        QCOMPARE(s.cutRows(s.left), QString());
        QCOMPARE(s.files.paste(s.b).state, State::NoFiles);
        // Esc without a cut leaves the clipboard alone.
        QVERIFY(s.files.putFiles(s.a, kTwo, false));
        s.files.cancelCut(s.a);
        QVERIFY(s.files.hasFiles());
    }

    // The marks belong to the folder, not to the pane: a file of the same name elsewhere has none.
    void marksFollowTheFolder()
    {
        DESK(s);
        s.write(QDir(s.b).filePath(QStringLiteral("1.txt")));
        QVERIFY(s.files.putFiles(s.a, kTwo, true));
        PaneNavigator left(s.state, s.left);
        PaneNavigator right(s.state, s.right);
        left.openFolder(s.b);
        right.openFolder(s.a);
        QTRY_COMPARE_WITH_TIMEOUT(s.right.model()->rowCount(), 3, kWaitMs);
        QTRY_COMPARE_WITH_TIMEOUT(s.left.model()->rowCount(), 1, kWaitMs);
        QCOMPARE(s.cutRows(s.right), QStringLiteral("1.txt 2.txt"));
        QCOMPARE(s.cutRows(s.left), QString());
    }

    // Another program holds the clipboard: DUO does not say "copied" and marks nothing.
    void busyClipboard()
    {
        DESK(s);
        s.clipboard.busy = true;
        QVERIFY(!s.files.putFiles(s.a, kTwo, true));
        QCOMPARE(s.cutRows(s.left), QString());
        QVERIFY(!s.files.putText(QStringLiteral("text")));
    }
};

QTEST_GUILESS_MAIN(TestClipboard)

#include "tst_clipboard.moc"
