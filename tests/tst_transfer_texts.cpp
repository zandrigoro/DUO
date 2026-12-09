// Task 020-fix-11: the result line of a finished task names files and folders, never "0".

#include <QCoreApplication>
#include <QTest>
#include <QTranslator>

#include "transfer_texts.h"

using duo::app::TransferTexts;
using namespace duo::core;

namespace {

TransferTaskInfo finished(TransferKind kind, qint64 files, qint64 folders)
{
    TransferTaskInfo task;
    task.kind = kind;
    task.state = TransferState::Done;
    task.counting = false;
    task.copiedFiles = files;
    task.copiedFolders = folders;
    task.totalFiles = files;
    return task;
}

} // namespace

class TestTransferTexts : public QObject
{
    Q_OBJECT

private:
    QTranslator m_translator;

    void use(const QString &language)
    {
        QCoreApplication::removeTranslator(&m_translator);
        QVERIFY(m_translator.load(QStringLiteral(":/i18n/duo_%1.qm").arg(language)));
        QVERIFY(QCoreApplication::installTranslator(&m_translator));
    }

private slots:
    void resultLine_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<int>("kind");
        QTest::addColumn<qint64>("files");
        QTest::addColumn<qint64>("folders");
        QTest::addColumn<qint64>("alreadyThere");
        QTest::addColumn<QString>("expected");
        const int copy = int(TransferKind::Copy);
        const int move = int(TransferKind::Move);
        QTest::newRow("en files") << "en" << copy << qint64(12) << qint64(0) << qint64(0) << "Copied 12 files";
        QTest::newRow("en one file") << "en" << move << qint64(1) << qint64(0) << qint64(0) << "Moved 1 file";
        QTest::newRow("en one folder") << "en" << copy << qint64(0) << qint64(1) << qint64(0) << "Copied 1 folder";
        QTest::newRow("en folders") << "en" << move << qint64(0) << qint64(3) << qint64(0) << "Moved 3 folders";
        QTest::newRow("en both") << "en" << copy << qint64(12) << qint64(2) << qint64(0)
                                 << "Copied 12 files and 2 folders";
        QTest::newRow("en other parts stay") << "en" << copy << qint64(231) << qint64(0) << qint64(300)
                                             << "Copied 231 files · 300 already there";
        QTest::newRow("en nothing") << "en" << copy << qint64(0) << qint64(0) << qint64(0) << "Nothing changed";
        QTest::newRow("en only already there") << "en" << copy << qint64(0) << qint64(0) << qint64(12)
                                               << "12 already there";
        QTest::newRow("uk files") << "uk" << copy << qint64(12) << qint64(0) << qint64(0)
                                  << "Скопійовано 12 файлів";
        QTest::newRow("uk one file") << "uk" << move << qint64(1) << qint64(0) << qint64(0) << "Переміщено 1 файл";
        QTest::newRow("uk 231 files") << "uk" << copy << qint64(231) << qint64(0) << qint64(300)
                                      << "Скопійовано 231 файл · 300 вже були";
        QTest::newRow("uk one folder") << "uk" << copy << qint64(0) << qint64(1) << qint64(0)
                                       << "Скопійовано 1 папку";
        QTest::newRow("uk 3 folders") << "uk" << move << qint64(0) << qint64(3) << qint64(0)
                                      << "Переміщено 3 папки";
        QTest::newRow("uk 5 folders") << "uk" << copy << qint64(0) << qint64(5) << qint64(0)
                                      << "Скопійовано 5 папок";
        QTest::newRow("uk both") << "uk" << copy << qint64(12) << qint64(2) << qint64(0)
                                 << "Скопійовано 12 файлів і 2 папки";
        QTest::newRow("uk nothing") << "uk" << copy << qint64(0) << qint64(0) << qint64(0) << "Нічого не змінено";
    }
    void resultLine()
    {
        QFETCH(QString, language);
        QFETCH(int, kind);
        QFETCH(qint64, files);
        QFETCH(qint64, folders);
        QFETCH(qint64, alreadyThere);
        QFETCH(QString, expected);
        use(language);
        TransferTaskInfo task = finished(TransferKind(kind), files, folders);
        task.alreadyThere = alreadyThere;
        const QString line = TransferTexts::result(task);
        QCOMPARE(line, expected);
        QVERIFY2(!line.contains(QLatin1String(" 0")) && !line.startsWith(QLatin1Char('0')), qPrintable(line));
    }

    // Every object failed: only the failure text that exists, never "Copied 0".
    void allFailedShowsOnlyTheFailures()
    {
        use(QStringLiteral("en"));
        TransferTaskInfo task = finished(TransferKind::Copy, 0, 0);
        task.failures.append(TransferFailure());
        task.failures.append(TransferFailure());
        QCOMPARE(TransferTexts::result(task), QStringLiteral("Failed: 2 files"));
    }

    // A move on one volume that renamed one folder: the row says "Done: 1 folder", not 0.
    void renamedFolderIsDoneAsOneFolder()
    {
        use(QStringLiteral("en"));
        TransferTaskInfo task = finished(TransferKind::Move, 0, 1);
        task.countsObjects = true;
        task.singleFolder = true;
        task.totalFiles = 1;
        task.items.append(TransferItem());
        QCOMPARE(TransferTexts::progress(task), QStringLiteral("Done: 1 folder"));
        QCOMPARE(TransferTexts::result(task), QStringLiteral("Moved 1 folder"));
    }
};

QTEST_GUILESS_MAIN(TestTransferTexts)
#include "tst_transfer_texts.moc"
