// Tasks 020-fix-11 and 020-fix-12: the result line, "Подробиці" and the question card texts.

#include <QCoreApplication>
#include <QSet>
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
    // Design section 7: the short line, "Подробиці" when something is not done or replaced.
    void resultLine_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<int>("kind");
        QTest::addColumn<qint64>("total");
        QTest::addColumn<QList<qint64>>("groups"); // objects per ResultGroup, in its order
        QTest::addColumn<QString>("separate");
        QTest::addColumn<QString>("expected");
        const int copy = int(TransferKind::Copy);
        const int move = int(TransferKind::Move);
        //                       Done Trash Del  (2) There Same Kept Newer NotReg Cancel Failed
        const QList<qint64> all{250, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        const QList<qint64> some{137, 0, 0, 0, 100, 0, 13, 0, 0, 0, 0};
        const QList<qint64> replaced{230, 20, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        const QList<qint64> separate{50, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        const QList<qint64> none{0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0};
        const QList<qint64> failedSome{10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2};
        QTest::newRow("uk all") << "uk" << copy << qint64(250) << all << QString() << "Скопійовано 250";
        QTest::newRow("uk move all") << "uk" << move << qint64(250) << all << QString() << "Переміщено 250";
        QTest::newRow("uk some") << "uk" << copy << qint64(250) << some << QString()
                                 << "Скопійовано 137 з 250 · Подробиці";
        QTest::newRow("uk replaced") << "uk" << copy << qint64(250) << replaced << QString()
                                     << "Скопійовано 250 · Подробиці";
        QTest::newRow("uk separate") << "uk" << copy << qint64(50) << separate << "9.12.2026 (2)"
                                     << "Скопійовано 50 у «9.12.2026 (2)»";
        QTest::newRow("uk nothing") << "uk" << copy << qint64(1) << none << QString()
                                    << "Не скопійовано нічого · Подробиці";
        QTest::newRow("uk move nothing") << "uk" << move << qint64(1) << none << QString()
                                         << "Не переміщено нічого · Подробиці";
        QTest::newRow("uk failed") << "uk" << copy << qint64(12) << failedSome << QString()
                                   << "Скопійовано 10 з 12 · Подробиці";
        QTest::newRow("en all") << "en" << copy << qint64(250) << all << QString() << "Copied 250";
        QTest::newRow("en some") << "en" << copy << qint64(250) << some << QString()
                                 << "Copied 137 of 250 · Details";
        QTest::newRow("en separate") << "en" << move << qint64(50) << separate << "9.12.2026 (2)"
                                     << "Moved 50 to “9.12.2026 (2)”";
        QTest::newRow("en nothing") << "en" << copy << qint64(1) << none << QString()
                                    << "Nothing copied · Details";
    }
    void resultLine()
    {
        QFETCH(QString, language);
        QFETCH(int, kind);
        QFETCH(qint64, total);
        QFETCH(QList<qint64>, groups);
        QFETCH(QString, separate);
        QFETCH(QString, expected);
        use(language);
        TransferTaskInfo task = finished(TransferKind(kind), 0, 0);
        task.totalObjects = total;
        for (int g = 0; g < kResultGroupCount; ++g)
            task.groups[size_t(g)].files = groups.value(g);
        if (groups.value(int(ResultGroup::Failed)) > 0)
            task.failures.append(TransferFailure());
        if (!separate.isEmpty())
            task.separateFolders << separate;
        const QString line = TransferTexts::resultLine(task);
        QCOMPARE(line, expected);
        QVERIFY2(!line.contains(QLatin1String(" 0")) && !line.startsWith(QLatin1Char('0')), qPrintable(line));
        QVERIFY(!line.contains(QLatin1String("Nothing changed")));
        QVERIFY(!line.contains(QStringLiteral("Нічого не змінено")));
    }

    // An empty folder copied twice: "Не скопійовано нічого · Подробиці", "Уже були: 1 папка".
    void emptyFolderTwice()
    {
        use(QStringLiteral("uk"));
        TransferTaskInfo task = finished(TransferKind::Copy, 0, 0);
        task.totalObjects = 1;
        task.groups[size_t(ResultGroup::AlreadyThere)].folders = 1;
        QCOMPARE(TransferTexts::resultLine(task), QStringLiteral("Не скопійовано нічого · Подробиці"));
        const ResultGroupInfo &group = task.group(ResultGroup::AlreadyThere);
        QCOMPARE(TransferTexts::groupTitle(task.kind, ResultGroup::AlreadyThere) + QStringLiteral(": ")
                     + TransferTexts::objectCount(group.files, group.folders),
                 QStringLiteral("Уже були: 1 папка"));
    }

    // Every group of "Подробиці" has a name, for a copy and for a move; counts never say "0".
    void everyGroupNamed_data()
    {
        QTest::addColumn<int>("kind");
        QTest::newRow("copy") << int(TransferKind::Copy);
        QTest::newRow("move") << int(TransferKind::Move);
    }
    void everyGroupNamed()
    {
        QFETCH(int, kind);
        use(QStringLiteral("uk"));
        QSet<QString> titles;
        for (int g = 0; g < kResultGroupCount; ++g) {
            const QString title = TransferTexts::groupTitle(TransferKind(kind), ResultGroup(g));
            QVERIFY(!title.isEmpty());
            titles.insert(title);
        }
        QCOMPARE(titles.size(), kResultGroupCount);
        QCOMPARE(TransferTexts::objectCount(3, 1), QStringLiteral("3 файли і 1 папка"));
        QCOMPARE(TransferTexts::objectCount(5, 0), QStringLiteral("5 файлів"));
        QCOMPARE(TransferTexts::groupTitle(TransferKind::Copy, ResultGroup::ReplacedDeleted),
                 QStringLiteral("Замінено (старі видалено назавжди)"));
    }

    // A task that did not start says why: "Не скопійовано: не вистачає місця (…)".
    void notStartedSaysWhy()
    {
        use(QStringLiteral("uk"));
        TransferTaskInfo task = finished(TransferKind::Copy, 0, 0);
        task.state = TransferState::Failed;
        TransferProblem problem;
        problem.kind = TransferProblem::Kind::NotEnoughSpace;
        problem.neededBytes = 12LL * 1024 * 1024 * 1024;
        problem.availableBytes = 3LL * 1024 * 1024 * 1024;
        task.problem = problem;
        const QString line = TransferTexts::result(task);
        QVERIFY2(line.startsWith(QStringLiteral("Не скопійовано: не вистачає місця (потрібно ")), qPrintable(line));
    }

    // The photographer's card (3.1): each button's outcome in numbers.
    void photographerCard()
    {
        use(QStringLiteral("uk"));
        TransferQuestion question;
        ConflictFolder folder;
        folder.source = QStringLiteral("D:/Маки/9.12.2026");
        folder.targetPath = QStringLiteral("D:/Мальви/9.12.2026");
        folder.separateName = QStringLiteral("9.12.2026 (2)");
        folder.fileCount = 20;
        folder.newFiles = 30;
        folder.existingFiles = 20;
        folder.incomingFiles = 50;
        question.folders << folder;
        const auto summary = TransferTexts::summarize(question);
        QCOMPARE(TransferTexts::outcomes(summary),
                 (QList<ConflictOutcome>{ConflictOutcome::Separate, ConflictOutcome::Incoming,
                                         ConflictOutcome::Existing, ConflictOutcome::Both}));
        QCOMPARE(TransferTexts::outcomeButton(summary, ConflictOutcome::Incoming), QStringLiteral("Замінити 20"));
        QCOMPARE(TransferTexts::outcomeButton(summary, ConflictOutcome::Existing), QStringLiteral("Залишити наявні 20"));
        QCOMPARE(TransferTexts::outcomeText(summary, ConflictOutcome::Separate),
                 QStringLiteral("нові підуть у «9.12.2026 (2)», наявна папка не зміниться"));
        QCOMPARE(TransferTexts::outcomeText(summary, ConflictOutcome::Incoming),
                 QStringLiteral("20 наявних підуть у Кошик, у папці буде 50 нових"));
        QCOMPARE(TransferTexts::outcomeText(summary, ConflictOutcome::Existing),
                 QStringLiteral("20 наявних лишаться, додадуться 30 нових"));
        QCOMPARE(TransferTexts::outcomeText(summary, ConflictOutcome::Both),
                 QStringLiteral("20 нових збережуться як «назва (2)», разом 70"));
        // 3.7: no Trash on the target disk.
        question.trash = false;
        QCOMPARE(TransferTexts::outcomeText(TransferTexts::summarize(question), ConflictOutcome::Incoming),
                 QStringLiteral("20 наявних буде видалено назавжди, у папці буде 50 нових"));
    }

    // The backup card (3.2): "9 … 3 наявні новіші".
    void backupCard()
    {
        use(QStringLiteral("uk"));
        TransferQuestion question;
        ConflictFolder folder;
        folder.source = QStringLiteral("D:/Фото");
        folder.targetPath = QStringLiteral("E:/Фото");
        folder.fileCount = 12;
        folder.sameFiles = 5000;
        folder.newFiles = 40;
        folder.existingNewer = 3;
        question.folders << folder;
        const auto summary = TransferTexts::summarize(question);
        QCOMPARE(TransferTexts::outcomes(summary),
                 (QList<ConflictOutcome>{ConflictOutcome::Newer, ConflictOutcome::Existing, ConflictOutcome::Both}));
        QCOMPARE(TransferTexts::outcomeButton(summary, ConflictOutcome::Newer), QStringLiteral("Оновити до новіших"));
        QCOMPARE(TransferTexts::outcomeText(summary, ConflictOutcome::Newer),
                 QStringLiteral("9 старіших версій підуть у Кошик, 3 наявні новіші й лишаться"));
        QCOMPARE(TransferTexts::outcomeText(summary, ConflictOutcome::Existing),
                 QStringLiteral("12 наявних лишаться, додадуться 40 нових"));
        QCOMPARE(TransferTexts::outcomeText(summary, ConflictOutcome::Both),
                 QStringLiteral("12 нових збережуться як «назва (2)»"));
    }

    // Several folders (3.4): "Окремою папкою" only when every one merges.
    void severalFoldersCard()
    {
        use(QStringLiteral("uk"));
        TransferQuestion question;
        ConflictFolder direct;
        direct.fileCount = 1;
        ConflictFolder merged;
        merged.source = QStringLiteral("D:/A");
        merged.fileCount = 2;
        question.folders << direct << merged;
        QVERIFY(!TransferTexts::outcomes(TransferTexts::summarize(question)).contains(ConflictOutcome::Separate));
        QVERIFY(TransferTexts::outcomes(TransferTexts::summarize(question, 1)).contains(ConflictOutcome::Separate));
        QCOMPARE(TransferTexts::summarize(question).different, 3);
    }

    // A move on one volume that renamed one folder: the row says "Done: 1 folder", not 0.
    void renamedFolderIsDoneAsOneFolder()
    {
        use(QStringLiteral("en"));
        TransferTaskInfo task = finished(TransferKind::Move, 0, 1);
        task.countsObjects = true;
        task.singleFolder = true;
        task.totalFiles = 1;
        task.totalObjects = 1;
        task.groups[size_t(ResultGroup::Done)].folders = 1;
        task.items.append(TransferItem());
        QCOMPARE(TransferTexts::progress(task), QStringLiteral("Done: 1 folder"));
        QCOMPARE(TransferTexts::resultLine(task), QStringLiteral("Moved 1"));
    }
};

QTEST_GUILESS_MAIN(TestTransferTexts)
#include "tst_transfer_texts.moc"
