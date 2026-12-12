#include "duo/core/viewer.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace duo::core;

class TestViewer : public QObject
{
    Q_OBJECT
private slots:
    void types()
    {
        for (const auto &ext : QStringLiteral("jpg JPEG png gif bmp webp svg ico").split(u' '))
            QCOMPARE(previewKind(ext, {}), PreviewKind::Picture);
        QCOMPARE(previewKind(QStringLiteral("cpp"), {}), PreviewKind::Text);
        QCOMPARE(previewKind({}, "Привіт\n"), PreviewKind::Text);
        QCOMPARE(previewKind({}, "%PDF-1.5"), PreviewKind::Card);
        QCOMPARE(previewKind({}, QByteArray("a\0b", 3)), PreviewKind::Card);
        QCOMPARE(detectEncoding("Привіт"), Encoding::Utf8);
        QCOMPARE(detectEncoding("\xef\xbb\xbf"), Encoding::Utf8);
        QCOMPARE(detectEncoding("\xff\xfe"), Encoding::Utf16LE);
        QCOMPARE(detectEncoding("\xfe\xff"), Encoding::Utf16BE);
        const auto cp = QByteArray::fromHex("cff0e8e2b3f2");
        QCOMPARE(detectEncoding(cp), Encoding::System);
        QCOMPARE(decodeText(cp, Encoding::Windows1251), QStringLiteral("Привіт"));
    }

    void sparseIndex()
    {
        QTemporaryDir folder;
        QFile file(folder.filePath(QStringLiteral("lines.log")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        const QByteArray block = QByteArray("a\n").repeated(1024 * 1024);
        for (int i = 0; i < 17; ++i)
            QCOMPARE(file.write(block), block.size());
        QCOMPARE(file.write("middle\r\nlast"), 12);
        QCOMPARE(file.write("\n"), 1);
        for (int i = 0; i < 17; ++i)
            QCOMPARE(file.write(block), block.size());
        file.close();
        std::atomic_bool cancel = false;
        TextIndex index(file.fileName(), Encoding::Utf8);
        QCOMPARE(index.page(0, 1, cancel), QStringList{"a"});
        index.scan(cancel);
        QCOMPARE(index.lines(), 34 * 1024 * 1024 + 2);
        QVERIFY(index.checkpoints() <= 65536);
        QCOMPARE(index.page(17 * 1024 * 1024, 2, cancel), QStringList({"middle", "last"}));
        cancel = true;
        QVERIFY(index.page(123, 10, cancel).isEmpty());
    }

    void utf16AndFolders()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        QVERIFY(QDir(folder.path()).mkdir(QStringLiteral("inner")));
        QFile file(folder.filePath(QStringLiteral("inner/test")));
        QVERIFY(file.open(QIODevice::WriteOnly));
        const auto bytes = QByteArray::fromHex("fffe41000d000a004200");
        QCOMPARE(file.write(bytes), bytes.size());
        file.close();
        std::atomic_bool cancel = false;
        TextIndex index(file.fileName(), Encoding::Utf16LE);
        index.scan(cancel);
        QCOMPARE(index.lines(), 2);
        QCOMPARE(index.page(0, 2, cancel), QStringList({"A", "B"}));
        const auto totals = countFolder(folder.path(), cancel);
        QVERIFY(totals);
        QCOMPARE(totals->files, 1);
        QCOMPARE(totals->folders, 1);
        QCOMPARE(totals->bytes, bytes.size());
        cancel = true;
        QVERIFY(!countFolder(folder.path(), cancel));
    }
};

QTEST_GUILESS_MAIN(TestViewer)
#include "tst_viewer.moc"
