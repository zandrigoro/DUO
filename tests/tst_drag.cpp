// Task 031: what a drop of files does (FileDrag), and the list of files as Windows gives it.

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <QtEndian>

#include <memory>

#include "duo/core/actions/file_drag.h"
#include "duo/core/platform/clipboard_files.h"
#include "duo/core/transfers/transfer_queue.h"
#include "test_support.h"

using namespace duo::core;
using namespace duo::core::platform;
using State = PasteResult::State;

namespace {

constexpr int kWaitMs = 20000;
constexpr DropWish kPlain{};
constexpr DropWish kCtrl{true, false, true, true};
constexpr DropWish kShift{false, true, true, true};

// "usb" in a path is another disk, "unknown" one that cannot be told.
class TwoDisks : public LocalTransferFileSystem
{
public:
    QString volumeId(const QString &path) override
    {
        if (path.contains(QLatin1String("unknown")))
            return {};
        return path.contains(QLatin1String("usb")) ? QStringLiteral("usb") : QStringLiteral("disk");
    }
};

// Folders "a" (1.txt, 2.txt, "sub" with "deep"), "b", "usb" and "unknown".
struct Desk
{
    Desk()
    {
        for (const char *folder : {"a/sub/deep", "a/subway", "b", "usb", "unknown"})
            QDir(dir.path()).mkpath(QLatin1String(folder));
        for (const char *name : {"a/1.txt", "a/2.txt", "b/3.txt"}) {
            QFile file(at(name));
            if (!file.open(QIODevice::WriteOnly) || file.write("duo") != 3)
                qWarning("cannot write %s", name);
        }
    }
    QString at(const char *name) const { return QDir(dir.path()).filePath(QLatin1String(name)); }
    bool enter(const QList<const char *> &names)
    {
        QList<QUrl> urls;
        for (const char *name : names)
            urls << QUrl::fromLocalFile(at(name));
        QMimeData data;
        data.setUrls(urls);
        return drag.enter(data);
    }
    QStringList names(const char *folder) const
    {
        return QDir(at(folder)).entryList(QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Name);
    }
    bool finished() const { return !queue.hasActiveTasks(); }

    QTemporaryDir dir;
    std::shared_ptr<TwoDisks> fs = std::make_shared<TwoDisks>();
    TransferQueue queue{fs};
    FileDrag drag{fs, queue};
};

// A DROPFILES block as Explorer makes it.
QByteArray windowsList(const QStringList &paths, bool wide = true)
{
    QByteArray block(20, '\0');
    qToLittleEndian<quint32>(20, block.data());
    qToLittleEndian<quint32>(wide ? 1 : 0, block.data() + 16);
    QString names;
    for (const QString &path : paths)
        names += QString(path).replace(QLatin1Char('/'), QLatin1Char('\\')) + QChar(u'\0');
    names += QChar(u'\0');
    QByteArray text(names.size() * 2, '\0');
    qToLittleEndian<char16_t>(names.utf16(), names.size(), text.data());
    return block + text;
}

} // namespace

class TestDrag : public QObject
{
    Q_OBJECT

private slots:
    void effects()
    {
        Desk d;
        QVERIFY(d.enter({"a/1.txt"}));
        QCOMPARE(d.drag.effectAt(d.at("b"), kPlain), DropEffect::Move);
        QCOMPARE(d.drag.effectAt(d.at("b"), kCtrl), DropEffect::Copy);
        QCOMPARE(d.drag.effectAt(d.at("b"), kShift), DropEffect::Move);
        QCOMPARE(d.drag.effectAt(d.at("usb"), kPlain), DropEffect::Copy);
        QCOMPARE(d.drag.effectAt(d.at("usb"), kCtrl), DropEffect::Copy);
        QCOMPARE(d.drag.effectAt(d.at("usb"), kShift), DropEffect::Move);
        QCOMPARE(d.drag.effectAt(d.at("unknown"), kPlain), DropEffect::Copy);
        QCOMPARE(d.drag.effectAt(d.at("b"), DropWish{true, true, true, true}), DropEffect::Copy);
        QCOMPARE(d.drag.effectAt(QString(), kPlain), DropEffect::None);
    }

    // The other program may offer only one of them.
    void offers()
    {
        Desk d;
        QVERIFY(d.enter({"a/1.txt"}));
        const DropWish onlyCopy{false, false, true, false};
        QCOMPARE(d.drag.effectAt(d.at("b"), onlyCopy), DropEffect::Copy);
        QCOMPARE(d.drag.effectAt(d.at("b"), DropWish{false, true, true, false}), DropEffect::Copy);
        QCOMPARE(d.drag.effectAt(d.at("usb"), DropWish{false, false, false, true}), DropEffect::Move);
        // Asked for a copy: never a move instead.
        QCOMPARE(d.drag.effectAt(d.at("b"), DropWish{true, false, false, true}), DropEffect::None);
        QCOMPARE(d.drag.effectAt(d.at("b"), DropWish{false, false, false, false}), DropEffect::None);
    }

    void refused()
    {
        Desk d;
        QVERIFY(d.enter({"a/sub", "a/1.txt"}));
        for (const DropWish &wish : {kPlain, kCtrl, kShift}) {
            QCOMPARE(d.drag.effectAt(d.at("a/sub"), wish), DropEffect::None);
            QCOMPARE(d.drag.effectAt(d.at("a/sub/deep"), wish), DropEffect::None);
        }
        QCOMPARE(d.drag.effectAt(d.at("a/subway"), kPlain), DropEffect::Move); // only the name begins so
        QCOMPARE(d.drag.effectAt(d.at("a"), kPlain), DropEffect::None);
        QCOMPARE(d.drag.effectAt(d.at("a"), kShift), DropEffect::None);
        QCOMPARE(d.drag.effectAt(d.at("a"), kCtrl), DropEffect::Copy);
        QVERIFY(d.drag.isDragged(d.at("a"), QStringLiteral("1.txt")));
        QVERIFY(!d.drag.isDragged(d.at("a"), QStringLiteral("2.txt")));
        QVERIFY(!d.drag.isDragged(d.at("b"), QStringLiteral("1.txt")));
    }

    // The same folder under another path.
    void refusedThroughAlias()
    {
        Desk d;
        const QString alias = d.at("alias");
        QVERIFY(duo::tests::makeFolderAlias(d.at("a"), alias));
        QVERIFY(d.enter({"a/sub"}));
        QCOMPARE(d.drag.effectAt(alias, kPlain), DropEffect::None);
        QCOMPARE(d.drag.effectAt(alias + QStringLiteral("/sub/deep"), kPlain), DropEffect::None);
        QVERIFY(d.drag.isDragged(alias, QStringLiteral("sub")));
        // The alias itself is dragged into the folder it leads to: that is not into itself.
        QVERIFY(d.enter({"alias"}));
        QCOMPARE(d.drag.effectAt(d.at("a"), kPlain), DropEffect::Move);
    }

    void severalFolders()
    {
        Desk d;
        QVERIFY(d.enter({"a/1.txt", "b/3.txt"}));
        QCOMPARE(d.drag.effectAt(d.at("b"), kPlain), DropEffect::Move); // 1.txt comes
        QCOMPARE(d.drag.drop(d.at("b"), DropEffect::Move).state, State::Started);
        QTRY_VERIFY_WITH_TIMEOUT(d.finished(), kWaitMs);
        QCOMPARE(d.names("b"), (QStringList{QStringLiteral("1.txt"), QStringLiteral("3.txt")}));
    }

    void noFiles()
    {
        Desk d;
        QMimeData text;
        text.setText(QStringLiteral("text"));
        QVERIFY(!d.drag.enter(text));
        QCOMPARE(d.drag.effectAt(d.at("b"), kPlain), DropEffect::None);
        QVERIFY(d.enter({"a/1.txt"}));
        d.drag.leave();
        QCOMPARE(d.drag.effectAt(d.at("b"), kPlain), DropEffect::None);
        QCOMPARE(d.drag.drop(d.at("b"), DropEffect::Move).state, State::NoFiles);
        QVERIFY(d.queue.tasks().isEmpty());
    }

    void tasks()
    {
        Desk d;
        QVERIFY(d.enter({"a/1.txt", "a/sub"}));
        QCOMPARE(d.drag.drop(d.at("b"), DropEffect::Move).state, State::Started);
        QCOMPARE(d.queue.tasks().size(), 1);
        TransferTaskInfo task = d.queue.tasks().constLast();
        QCOMPARE(task.kind, TransferKind::Move);
        QCOMPARE(task.targetFolder, d.at("b"));
        QCOMPARE(task.items.size(), 2);
        QTRY_VERIFY_WITH_TIMEOUT(d.finished(), kWaitMs);
        QVERIFY(!QFile::exists(d.at("a/1.txt")) && QFile::exists(d.at("b/1.txt")) && QFile::exists(d.at("b/sub/deep")));

        QVERIFY(d.enter({"a/2.txt"}));
        QCOMPARE(d.drag.drop(d.at("b"), DropEffect::Copy).state, State::Started);
        QCOMPARE(d.queue.tasks().constLast().kind, TransferKind::Copy);
        QTRY_VERIFY_WITH_TIMEOUT(d.finished(), kWaitMs);
        QVERIFY(QFile::exists(d.at("a/2.txt")) && QFile::exists(d.at("b/2.txt")));

        QVERIFY(d.enter({"a/2.txt"}));
        QCOMPARE(d.drag.drop(d.at("b"), DropEffect::None).state, State::NoFiles);
        QCOMPARE(d.queue.tasks().size(), 2);
    }

    // Ctrl in the own folder: a copy with a number, without the question of Ctrl+V.
    void copyBeside()
    {
        Desk d;
        QVERIFY(d.enter({"a/1.txt"}));
        QCOMPARE(d.drag.drop(d.at("a"), DropEffect::Copy).state, State::Started);
        QTRY_VERIFY_WITH_TIMEOUT(d.finished(), kWaitMs);
        QCOMPARE(d.names("a").size(), 5); // 1, 2, sub, subway and the copy
        QVERIFY(QFile::exists(d.at("a/1.txt")));
    }

    void windowsFileList()
    {
        const QString root = duo::tests::isWindows() ? QStringLiteral("C:/") : QStringLiteral("/");
        const QStringList paths{root + QStringLiteral("Фото/1 a%20b.jpg"), root + QStringLiteral("Фото/2.jpg"),
                                root + QStringLiteral("other/3.jpg"), root + QStringLiteral("Фото/4.jpg")};
        QMimeData data;
        data.setUrls({QUrl::fromLocalFile(root + QStringLiteral("not-read"))});
        data.setData(QLatin1String(kWindowsFileList),
                     windowsList(paths + QStringList{paths.first(), root})); // twice, and a whole drive
        const ClipboardFiles files = readClipboardFiles(data, PlatformOs::Windows);
        QCOMPARE(files.paths, paths);
        QCOMPARE(foldersOf(files), (QStringList{root + QStringLiteral("Фото"), root + QStringLiteral("other")}));
        // Not for DUO: the URLs are read.
        const QStringList byUrl{root + QStringLiteral("not-read")};
        QCOMPARE(readClipboardFiles(data, PlatformOs::Linux).paths, byUrl);
        for (const QByteArray &bad : {QByteArray("short"), windowsList(paths, false), QByteArray(20, '\xff')}) {
            data.setData(QLatin1String(kWindowsFileList), bad);
            QCOMPARE(readClipboardFiles(data, PlatformOs::Windows).paths, byUrl);
        }
        // The end is missing.
        data.setData(QLatin1String(kWindowsFileList), windowsList({paths.first()}).chopped(4));
        QCOMPARE(readClipboardFiles(data, PlatformOs::Windows).paths, QStringList{paths.first()});
    }

    // What a drag gives other programs: the data of Ctrl+C without the effect Explorer would obey.
    void draggedData()
    {
        const QString root = duo::tests::isWindows() ? QStringLiteral("C:/") : QStringLiteral("/");
        const ClipboardFiles files{{root + QStringLiteral("a/1.txt")}, false};
        const QString effect = QStringLiteral("application/x-qt-windows-mime;value=\"Preferred DropEffect\"");
        QVERIFY(makeClipboardFiles(files, PlatformOs::Windows)->hasFormat(effect));
        const auto dragged = makeDraggedFiles(files, PlatformOs::Windows);
        QVERIFY(!dragged->hasFormat(effect));
        QCOMPARE(dragged->urls(), QList<QUrl>{QUrl::fromLocalFile(files.paths.first())});
        QCOMPARE(readClipboardFiles(*dragged, PlatformOs::Windows).paths, files.paths);
        QVERIFY(makeDraggedFiles(files, PlatformOs::Linux)->hasFormat(QStringLiteral("x-special/gnome-copied-files")));
    }
};

QTEST_GUILESS_MAIN(TestDrag)
#include "tst_drag.moc"
