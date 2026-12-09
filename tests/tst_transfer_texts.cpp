// Task 021: the words of the transfers (task rows, card, list windows, "Подробиці", status bar)
// are those of the approved mockup (docs/design/mockups/transfer-panel.dc.html), in Ukrainian
// and in English.

#include <QCoreApplication>
#include <QSet>
#include <QTest>
#include <QTranslator>

#include "file_action_texts.h"
#include "selection_texts.h"
#include "transfer_texts.h"

using duo::app::FileActionTexts;
using duo::app::SelectionTexts;
using duo::app::TransferTexts;
using namespace duo::core;
using Outcome = ConflictOutcome;

namespace {

constexpr qint64 kMB = 1024 * 1024;

TransferTaskInfo newTask(TransferKind kind, const QString &source, const QString &target)
{
    TransferTaskInfo task;
    task.id = 1;
    task.kind = kind;
    task.state = TransferState::Running;
    task.counting = false;
    task.targetFolder = target;
    task.items = {TransferItem{source, target}};
    return task;
}

TransferTaskInfo finished(TransferKind kind, const QList<std::pair<ResultGroup, qint64>> &groups)
{
    TransferTaskInfo task = newTask(kind, QStringLiteral("C:/Фото/Маки/9.12.2026"), QStringLiteral("C:/Фото/Мальви"));
    task.state = TransferState::Done;
    for (const auto &[group, files] : groups) {
        task.groups[size_t(group)].files = files;
        task.totalObjects += files;
    }
    return task;
}

// The mockup's "maky" (3.1) and "usb" (3.7).
TransferTaskInfo photographer(TransferKind kind = TransferKind::Copy, bool trash = true)
{
    const QString target = trash ? QStringLiteral("C:/Фото/Мальви") : QStringLiteral("E:/Квіти/Мальви");
    TransferTaskInfo task = newTask(kind, QStringLiteral("C:/Фото/Маки/9.12.2026"), target);
    task.state = TransferState::DecisionNeeded;
    task.folderCount = 1;
    task.fileCount = 50;
    task.totalBytes = 15 * kMB;
    TransferQuestion question;
    question.files.resize(20);
    question.trash = trash;
    question.removable = !trash;
    ConflictFolder folder;
    folder.source = QStringLiteral("C:/Фото/Маки/9.12.2026");
    folder.targetPath = target + QStringLiteral("/9.12.2026");
    folder.separateName = QStringLiteral("9.12.2026 (2)");
    folder.fileCount = 20;
    folder.newFiles = 30;
    folder.existingFiles = 20;
    folder.incomingFiles = 50;
    question.folders << folder;
    task.question = question;
    return task;
}

// The mockup's "backup" (3.2).
TransferTaskInfo backup()
{
    TransferTaskInfo task =
        newTask(TransferKind::Copy, QStringLiteral("C:/Знімки/Фото"), QStringLiteral("D:/Резерв"));
    task.state = TransferState::DecisionNeeded;
    TransferQuestion question;
    question.files.resize(12);
    ConflictFolder folder;
    folder.source = QStringLiteral("C:/Знімки/Фото");
    folder.targetPath = QStringLiteral("D:/Резерв/Фото");
    folder.fileCount = 12;
    folder.sameFiles = 5000;
    folder.newFiles = 40;
    folder.incomingFiles = 5052;
    folder.existingNewer = 3;
    question.folders << folder;
    task.question = question;
    return task;
}

// The mockup's "one" (3.5).
TransferTaskInfo oneFile(bool trash = true)
{
    TransferTaskInfo task =
        newTask(TransferKind::Copy, QStringLiteral("C:/Завантаження/звіт.pdf"), QStringLiteral("C:/Documents"));
    task.state = TransferState::DecisionNeeded;
    TransferQuestion question;
    TransferConflict file;
    file.source = QStringLiteral("C:/Завантаження/звіт.pdf");
    file.targetPath = QStringLiteral("C:/Documents/звіт.pdf");
    question.files << file;
    question.trash = trash;
    question.numberedName = QStringLiteral("звіт (2).pdf");
    ConflictFolder folder;
    folder.targetPath = QStringLiteral("C:/Documents");
    folder.fileCount = 1;
    folder.incomingFiles = 1;
    question.folders << folder;
    task.question = question;
    return task;
}

QList<KeepVersions> marks(int files, int replace, int skip, int both)
{
    QList<KeepVersions> rows(files);
    int row = 0;
    for (int i = 0; i < replace; ++i)
        rows[row++] = versionsFor(ConflictMark::Replace);
    for (int i = 0; i < skip; ++i)
        rows[row++] = versionsFor(ConflictMark::Skip);
    for (int i = 0; i < both; ++i)
        rows[row++] = versionsFor(ConflictMark::Both);
    return rows;
}

// Everything the card says, one line each: "title", "count text", "question", "[button] text".
QStringList lines(const TransferTexts::Card &card)
{
    QStringList all{card.title};
    for (const TransferTexts::Fact &fact : card.facts)
        all << fact.count + QLatin1Char(' ') + fact.text;
    all << card.question;
    for (const TransferTexts::Choice &choice : card.choices)
        all << QLatin1Char('[') + choice.button + QStringLiteral("] ") + choice.text;
    return all;
}

QList<Outcome> outcomes(const TransferTexts::Card &card)
{
    QList<Outcome> all;
    for (const TransferTexts::Choice &choice : card.choices)
        all << choice.outcome;
    return all;
}

} // namespace

class TestTransferTexts : public QObject
{
    Q_OBJECT

private:
    QTranslator m_translator;

    void use(const char *language)
    {
        QCoreApplication::removeTranslator(&m_translator);
        QVERIFY(m_translator.load(QStringLiteral(":/i18n/duo_%1.qm").arg(QLatin1String(language))));
        QVERIFY(QCoreApplication::installTranslator(&m_translator));
    }

private slots:
    // ---------------------------------------------------------------- the card

    void photographerCard()
    {
        use("uk");
        const TransferTexts::Card card = TransferTexts::card(photographer());
        QCOMPARE(lines(card),
                 (QStringList{
                     "Папка «9.12.2026» вже є в «Мальви». У ній:",
                     "20 файлів з однаковими іменами, але іншим розміром або датою (клікніть, щоб вирішити для кожного окремо)",
                     "30 файлів мають назви, яких там ще немає",
                     "Що зробити?",
                     "[Пропустити] 20 файлів з однаковими іменами не будуть копіюватися. Скопіюються лише 30.",
                     "[Замінити] 20 файлів з однаковими іменами будуть замінені. Старі підуть у Кошик.",
                     "[Зберегти обидва] 20 файлів з однаковими іменами збережуться як «назва (2)». Наявні лишаться.",
                     "[Окремою папкою] Усі 50 файлів підуть у нову папку «9.12.2026 (2)». Наявна папка не зміниться.",
                 }));
        QCOMPARE(outcomes(card), (QList{Outcome::Existing, Outcome::Incoming, Outcome::Both, Outcome::Separate}));
        QCOMPARE(card.facts[0].link, TransferTexts::Fact::Link::Conflicts);
        QCOMPARE(card.facts[1].link, TransferTexts::Fact::Link::NewNames);
        QCOMPARE(card.note, QStringLiteral("Поки ви не вирішите, у цю папку нічого не копіюється. "
                                           "Escape або «Скасувати» нічого не змінюють."));
        use("en");
        QCOMPARE(lines(TransferTexts::card(photographer())),
                 (QStringList{
                     "The folder “9.12.2026” is already in “Мальви”. It has:",
                     "20 files with the same names but another size or date (click to decide for each one)",
                     "30 files have names that are not there yet",
                     "What to do?",
                     "[Skip] 20 files with the same names will not be copied. Only 30 will be copied.",
                     "[Replace] 20 files with the same names will be replaced. The old ones go to the Trash.",
                     "[Keep both] 20 files with the same names will be saved as “name (2)”. The existing ones stay.",
                     "[As a separate folder] All 50 files go to the new folder “9.12.2026 (2)”. "
                     "The existing folder does not change.",
                 }));
    }

    // A move never says "copy".
    void photographerMoves()
    {
        use("uk");
        const TransferTexts::Card card = TransferTexts::card(photographer(TransferKind::Move));
        QCOMPARE(card.choices[0].text,
                 QStringLiteral("20 файлів з однаковими іменами не будуть переміщені. Перемістяться лише 30."));
        const QString all = lines(card).join(QLatin1Char('\n')) + card.note;
        QVERIFY2(!all.contains(QLatin1String("опію")), qPrintable(all));
    }

    // 3.7: said before anything happens.
    void noTrash()
    {
        use("uk");
        QCOMPARE(TransferTexts::forGood(), QStringLiteral("буде видалено назавжди"));
        QCOMPARE(TransferTexts::card(photographer(TransferKind::Copy, false)).choices[1].text,
                 QStringLiteral("20 файлів з однаковими іменами будуть замінені. "
                                "Старі буде видалено назавжди (на флешці немає Кошика)."));
        TransferTaskInfo fixed = photographer(TransferKind::Copy, false);
        fixed.question->removable = false; // a network folder is not a stick
        QVERIFY(TransferTexts::card(fixed).choices[1].text.endsWith(QStringLiteral("(на цьому диску немає Кошика).")));
        QCOMPARE(TransferTexts::card(photographer(TransferKind::Copy, false), marks(20, 3, 2, 0)).choices[1].text,
                 QStringLiteral("15 файлів з однаковими іменами будуть замінені. Старі буде видалено назавжди. "
                                "Інші 5 — як ви вибрали окремо."));
        QCOMPARE(TransferTexts::card(oneFile(false)).choices[1].text,
                 QStringLiteral("Наявний файл буде замінено. Старий буде видалено назавжди (на цьому диску немає Кошика)."));
        TransferTaskInfo update = backup();
        update.question->trash = false;
        QVERIFY(TransferTexts::card(update).choices[3].text.contains(TransferTexts::forGood()));
        use("en");
        const QString english = TransferTexts::card(photographer(TransferKind::Copy, false)).choices[1].text;
        QCOMPARE(english, QStringLiteral("20 files with the same names will be replaced. The old ones will be "
                                         "deleted for good (a USB stick has no Trash)."));
        QVERIFY(english.contains(TransferTexts::forGood()));
    }

    void backupCard()
    {
        use("uk");
        const TransferTexts::Card card = TransferTexts::card(backup());
        QCOMPARE(lines(card),
                 (QStringList{
                     "У «Фото» на диску D: уже є копія. Порівняно з нею:",
                     "12 файлів з однаковими іменами, але іншим розміром або датою: 9 тут новіші, 3 там новіші",
                     "5000 файлів точно такі самі (назва, розмір і дата): їх не копіюю",
                     "40 файлів мають назви, яких там ще немає",
                     "Що зробити?",
                     "[Пропустити] 12 файлів з однаковими іменами не будуть копіюватися.",
                     "[Замінити] 12 файлів з однаковими іменами будуть замінені, навіть 3, що там новіші. "
                     "Старі підуть у Кошик.",
                     "[Зберегти обидва] 12 файлів з однаковими іменами збережуться як «назва (2)».",
                     "[Замінити лише старіші] Будуть замінені 9, що там старіші. 3 новіші лишаться.",
                 }));
        QCOMPARE(card.facts[1].link, TransferTexts::Fact::Link::None);
        use("en");
        QCOMPARE(lines(TransferTexts::card(backup())),
                 (QStringList{
                     "“Фото” on drive D: already has a copy. Compared with it:",
                     "12 files with the same names but another size or date: 9 newer here, 3 newer there",
                     "5000 files exactly the same (name, size and date): I do not copy them",
                     "40 files have names that are not there yet",
                     "What to do?",
                     "[Skip] 12 files with the same names will not be copied.",
                     "[Replace] 12 files with the same names will be replaced, even 3 newer there. "
                     "The old ones go to the Trash.",
                     "[Keep both] 12 files with the same names will be saved as “name (2)”.",
                     "[Replace only older ones] 9 older there will be replaced. 3 newer stay.",
                 }));
    }

    void oneFileCard()
    {
        use("uk");
        const TransferTexts::Card card = TransferTexts::card(oneFile());
        QVERIFY(card.oneFile);
        QCOMPARE(lines(card), (QStringList{
                                  "Файл «звіт.pdf» уже є в «Documents»",
                                  "Що зробити?",
                                  "[Пропустити] Файл не буде копіюватися. Наявний лишиться.",
                                  "[Замінити] Наявний файл буде замінено. Старий піде в Кошик.",
                                  "[Зберегти обидва] Новий збережеться як «звіт (2).pdf».",
                              }));
        use("en");
        QCOMPARE(lines(TransferTexts::card(oneFile())),
                 (QStringList{
                     "The file “звіт.pdf” is already in “Documents”",
                     "What to do?",
                     "[Skip] The file will not be copied. The existing one stays.",
                     "[Replace] The existing file will be replaced. The old one goes to the Trash.",
                     "[Keep both] The new one will be saved as “звіт (2).pdf”.",
                 }));
    }

    // After "Готово" with 5 of 20 marked.
    void markedCard()
    {
        use("uk");
        QCOMPARE(lines(TransferTexts::card(photographer(), marks(20, 3, 2, 0))),
                 (QStringList{
                     "Папка «9.12.2026» вже є в «Мальви». У ній:",
                     "20 файлів з однаковими іменами: для 5 ви вибрали окремо (3 замінити, 2 пропустити), "
                     "решта 15 — за кнопкою нижче.",
                     "30 файлів мають назви, яких там ще немає",
                     "Що зробити з рештою 15?",
                     "[Пропустити] 15 файлів з однаковими іменами не будуть копіюватися. Інші 5 — як ви вибрали окремо.",
                     "[Замінити] 15 файлів з однаковими іменами будуть замінені. Старі підуть у Кошик. "
                     "Інші 5 — як ви вибрали окремо.",
                     "[Зберегти обидва] 15 файлів з однаковими іменами збережуться як «назва (2)». "
                     "Інші 5 — як ви вибрали окремо.",
                     "[Окремою папкою] Усі 50 файлів підуть у нову папку «9.12.2026 (2)». Наявна папка не зміниться. "
                     "Ваш окремий вибір тут не діє.",
                 }));
        QCOMPARE(TransferTexts::card(backup(), marks(12, 1, 0, 1)).choices[3].text,
                 QStringLiteral("З 10 файлів будуть замінені ті, що там старіші. Інші 2 — як ви вибрали окремо."));
        use("en");
        const TransferTexts::Card card = TransferTexts::card(photographer(), marks(20, 3, 2, 0));
        QCOMPARE(card.facts[0].text, QStringLiteral("with the same names: for 5 you chose separately (3 to replace, "
                                                    "2 to skip), the other 15 — by the button below."));
        QCOMPARE(card.question, QStringLiteral("What to do with the other 15?"));
        QCOMPARE(card.choices[0].text, QStringLiteral("15 files with the same names will not be copied. "
                                                      "The other 5 — as you chose separately."));
    }

    // Every row marked: one button, "Продовжити".
    void allMarkedCard()
    {
        use("uk");
        const TransferTexts::Card card = TransferTexts::card(photographer(), marks(20, 12, 7, 1));
        QCOMPARE(outcomes(card), QList{Outcome::PerFile});
        QCOMPARE(lines(card),
                 (QStringList{
                     "Папка «9.12.2026» вже є в «Мальви». У ній:",
                     "20 файлів з однаковими іменами: для 20 ви вибрали окремо (12 замінити, 7 пропустити, "
                     "1 зберегти обидва). Натисніть «Продовжити».",
                     "30 файлів мають назви, яких там ще немає",
                     "Ви вирішили для всіх.",
                     "[Продовжити] Як ви вибрали: 12 буде замінено (старі в Кошик), 7 не копіюватимуться, "
                     "1 збережуться як «назва (2)». Також скопіюються 30 з новими назвами.",
                 }));
        use("en");
        QCOMPARE(lines(TransferTexts::card(photographer(), marks(20, 12, 8, 0))).last(),
                 QStringLiteral("[Continue] As you chose: 12 will be replaced (the old ones go to the Trash), "
                                "8 will not be copied. 30 with new names will be copied too."));
    }

    // Several folders: "Окремою папкою" only when every one merges.
    void severalFoldersCard()
    {
        use("uk");
        TransferTaskInfo task = photographer();
        ConflictFolder second = task.question->folders.first();
        second.fileCount = 2;
        second.incomingFiles = 2;
        second.newFiles = 0;
        task.question->folders << second;
        task.question->files.resize(22);
        TransferTexts::Card card = TransferTexts::card(task);
        QCOMPARE(card.title, QStringLiteral("У 2 папках уже є файли з такими самими іменами:"));
        QCOMPARE(card.facts[0].count, QStringLiteral("22 файли"));
        QCOMPARE(card.choices.last().text,
                 QStringLiteral("Усі 52 файли підуть у нові папки поруч із наявними. Наявні не зміняться."));
        task.question->folders[1].source.clear(); // files chosen directly
        QVERIFY(!outcomes(TransferTexts::card(task)).contains(Outcome::Separate));
    }

    void listWindows()
    {
        use("uk");
        QCOMPARE(TransferTexts::conflictListTitle(20),
                 QStringLiteral("20 файлів з такими самими назвами: що зробити з кожним"));
        QCOMPARE(TransferTexts::newNamesTitle(30), QStringLiteral("Файли з назвами, яких там ще немає (30)"));
        QCOMPARE(TransferTexts::conflictListFooter(countMarks(marks(20, 0, 0, 0)), 20),
                 QStringLiteral("Позначте лише ті файли, для яких потрібна інша дія"));
        QCOMPARE(TransferTexts::conflictListFooter(countMarks(marks(20, 3, 2, 0)), 20),
                 QStringLiteral("Вибрано окремо: 5; решта 15 — за кнопкою на картці"));
        QCOMPARE(TransferTexts::conflictListFooter(countMarks(marks(20, 20, 0, 0)), 20),
                 QStringLiteral("Вибрано окремо: 20; вирішено для всіх"));
        use("en");
        QCOMPARE(TransferTexts::conflictListFooter(countMarks(marks(20, 3, 2, 0)), 20),
                 QStringLiteral("Chosen separately: 5; the other 15 — by the button on the card"));
    }

    // ---------------------------------------------------------------- the rows

    void activeRows()
    {
        use("uk");
        TransferTexts::Row row = TransferTexts::row(photographer());
        QCOMPARE(row.kind, QStringLiteral("Копіювання"));
        QCOMPARE(row.what, QStringLiteral("1 папку, 50 файлів з «Маки» у «Мальви»"));
        QCOMPARE(row.bytes, TransferTexts::size(0) + QStringLiteral(" з ") + TransferTexts::size(15 * kMB));
        QCOMPARE(row.percent, QStringLiteral("0%"));
        QCOMPARE(TransferTexts::row(photographer(TransferKind::Copy, false)).what,
                 QStringLiteral("1 папку, 50 файлів з «Маки» у «Мальви» на E:"));

        TransferTaskInfo queued = newTask(TransferKind::Move, QStringLiteral("C:/Telegram Desktop/x"),
                                          QStringLiteral("C:/Users/AZ"));
        queued.state = TransferState::Queued;
        queued.counting = true;
        queued.folderCount = 1;
        queued.fileCount = 67;
        queued.waitsForFolders = true;
        row = TransferTexts::row(queued);
        QCOMPARE(row.kind, QStringLiteral("Переміщення"));
        QCOMPARE(row.what,
                 QStringLiteral("1 папку, 67 файлів з «Telegram Desktop» у «AZ» · чекає: ці папки вже в роботі"));
        QCOMPARE(row.what.right(row.tail), QStringLiteral(" · чекає: ці папки вже в роботі"));
        use("en");
        QCOMPARE(TransferTexts::row(photographer()).what, QStringLiteral("1 folder, 50 files from “Маки” to “Мальви”"));
    }

    void finishedRows_data()
    {
        using Groups = QList<std::pair<ResultGroup, qint64>>;
        QTest::addColumn<int>("kind");
        QTest::addColumn<Groups>("groups");
        QTest::addColumn<QString>("number"); // between "Скопійовано " and the route
        QTest::addColumn<bool>("details");
        const int copy = int(TransferKind::Copy);
        const int move = int(TransferKind::Move);
        QTest::newRow("all new") << copy << Groups{{ResultGroup::Done, 250}} << "250" << false;
        QTest::newRow("moved") << move << Groups{{ResultGroup::Done, 250}} << "250" << false;
        QTest::newRow("some") << copy
                              << Groups{{ResultGroup::Done, 120},
                                        {ResultGroup::ReplacedToTrash, 17},
                                        {ResultGroup::AlreadyThere, 104},
                                        {ResultGroup::KeptExisting, 9}}
                              << "137 з 250" << true;
        QTest::newRow("replaced") << copy << Groups{{ResultGroup::Done, 30}, {ResultGroup::ReplacedToTrash, 20}}
                                  << "50" << true;
        QTest::newRow("both") << move << Groups{{ResultGroup::Done, 30}, {ResultGroup::Numbered, 20}} << "50" << true;
        QTest::newRow("separate") << copy << Groups{{ResultGroup::Separate, 50}} << "50 у «9.12.2026 (2)»" << false;
        QTest::newRow("older replaced") << copy
                                        << Groups{{ResultGroup::Done, 40},
                                                  {ResultGroup::ReplacedOlderToTrash, 9},
                                                  {ResultGroup::ExistingNewer, 3},
                                                  {ResultGroup::AlreadyThere, 5000}}
                                        << "49 з 5052" << true;
        QTest::newRow("skipped") << copy << Groups{{ResultGroup::KeptExisting, 1}} << "0 з 1" << true;
    }
    void finishedRows()
    {
        using Groups = QList<std::pair<ResultGroup, qint64>>;
        QFETCH(int, kind);
        QFETCH(Groups, groups);
        QFETCH(QString, number);
        QFETCH(bool, details);
        use("uk");
        TransferTaskInfo task = finished(TransferKind(kind), groups);
        if (task.group(ResultGroup::Separate).objects() > 0)
            task.separateFolders << QStringLiteral("9.12.2026 (2)");
        const QString verb = kind == int(TransferKind::Copy) ? QStringLiteral("Скопійовано") : QStringLiteral("Переміщено");
        const TransferTexts::Row row = TransferTexts::row(task);
        QCOMPARE(row.kind, verb);
        QCOMPARE(row.what, number + QStringLiteral(" з «Маки» у «Мальви»"));
        QCOMPARE(row.details, details);
        QCOMPARE(TransferTexts::result(task), verb + QLatin1Char(' ') + number);

        // The groups that say "Скопійовано" or "Збережено" add up to the number in the row.
        qint64 sum = 0;
        for (int g = 0; g < kResultGroupCount; ++g) {
            const QString title = TransferTexts::groupTitle(task, ResultGroup(g));
            if (title.startsWith(verb) || title.startsWith(QStringLiteral("Збережено")))
                sum += task.group(ResultGroup(g)).objects();
        }
        QCOMPARE(QString::number(sum), number.section(QLatin1Char(' '), 0, 0));
    }

    void failedRows()
    {
        use("uk");
        TransferTaskInfo task = finished(TransferKind::Copy, {{ResultGroup::Done, 248}, {ResultGroup::Failed, 2}});
        TransferFailure failure;
        failure.cause = platform::SystemErrorCause::NoAccess;
        task.failures = {failure, failure};
        TransferTexts::Row row = TransferTexts::row(task);
        QCOMPARE(row.what, QStringLiteral("248 з 250 з «Маки» у «Мальви» · 2: немає доступу"));
        QCOMPARE(row.what.right(row.tail), QStringLiteral(" · 2: немає доступу"));
        QCOMPARE(row.tone, TransferTexts::Row::Tone::Bad);
        QVERIFY(row.details);
        failure.cause = platform::SystemErrorCause::InUse;
        task.failures << failure;
        QCOMPARE(TransferTexts::failureSummary(task), QStringLiteral("2: немає доступу, 1: зайнято іншою програмою"));

        // It did not start: a name, not a path; the path is the tooltip.
        task = newTask(TransferKind::Copy, QStringLiteral("D:/Флешка-копія"), QStringLiteral("D:/Флешка-копія/x"));
        task.state = TransferState::Failed;
        task.problem = TransferProblem();
        task.problem->kind = TransferProblem::Kind::IntoItself;
        task.problem->path = QStringLiteral("D:/Флешка-копія");
        row = TransferTexts::row(task);
        QCOMPARE(row.kind, QStringLiteral("Не скопійовано"));
        QCOMPARE(row.what, QStringLiteral("«Флешка-копія» не можна скопіювати саму в себе"));
        QVERIFY(row.toolTip.contains(QLatin1String("D:")));
        QVERIFY(!row.details);
        task.problem->kind = TransferProblem::Kind::TargetMissing;
        QCOMPARE(TransferTexts::row(task).what, QStringLiteral("папки «Флешка-копія» вже немає"));
        task.problem->kind = TransferProblem::Kind::NotEnoughSpace;
        task.problem->neededBytes = 12 * 1024 * kMB;
        const QString line = TransferTexts::result(task);
        QVERIFY2(line.startsWith(QStringLiteral("Не скопійовано: не вистачає місця (потрібно ")), qPrintable(line));
        use("en");
        task.problem->kind = TransferProblem::Kind::IntoItself;
        QCOMPARE(TransferTexts::result(task), QStringLiteral("Not copied: “Флешка-копія” cannot be copied into itself"));
    }

    // ---------------------------------------------------------------- "Подробиці"

    void groupNames()
    {
        use("uk");
        TransferTaskInfo task = finished(TransferKind::Copy, {});
        task.separateFolders << QStringLiteral("9.12.2026 (2)");
        const QStringList copied{
            "Скопійовано як нові",
            "Скопійовано із заміною (старі в Кошику)",
            "Скопійовано із заміною (старі видалено назавжди)",
            "Скопійовано із заміною старіших (старі в Кошику)",
            "Скопійовано із заміною старіших (старі видалено назавжди)",
            "Збережено обидва: нові як «назва (2)»",
            "Скопійовано в нову папку «9.12.2026 (2)»",
            "Не скопійовано: ви пропустили",
            "Не скопійовано: наявні новіші",
            "Не скопійовано: точно такі самі вже були",
            "Не скопійовано: уже на цьому місці",
            "Не скопійовано: це не звичайний файл",
            "Не скопійовано: ви скасували",
            "Не скопійовано: помилка",
        };
        QCOMPARE(copied.size(), kResultGroupCount);
        for (const char *language : {"uk", "en"}) {
            use(language);
            QSet<QString> titles;
            for (const TransferKind kind : {TransferKind::Copy, TransferKind::Move}) {
                task.kind = kind;
                for (int g = 0; g < kResultGroupCount; ++g) {
                    const QString title = TransferTexts::groupTitle(task, ResultGroup(g));
                    titles << title;
                    if (qstrcmp(language, "uk") != 0)
                        continue;
                    QString expected = copied[g];
                    if (kind == TransferKind::Move)
                        expected.replace(QStringLiteral("Скопійовано"), QStringLiteral("Переміщено"))
                            .replace(QStringLiteral("Не скопійовано"), QStringLiteral("Не переміщено"));
                    QCOMPARE(title, expected);
                }
            }
            QCOMPARE(titles.size(), 2 * kResultGroupCount - 1); // "Збережено обидва" is one for both
        }
        // One file (the mockup's "one").
        use("uk");
        task = finished(TransferKind::Copy, {{ResultGroup::ReplacedToTrash, 1}, {ResultGroup::Numbered, 1}});
        task.numberedNames << QStringLiteral("звіт (2).pdf");
        QCOMPARE(TransferTexts::groupTitle(task, ResultGroup::ReplacedToTrash),
                 QStringLiteral("Скопійовано із заміною (старий у Кошику)"));
        QCOMPARE(TransferTexts::groupTitle(task, ResultGroup::Numbered),
                 QStringLiteral("Збережено обидва: новий як «звіт (2).pdf»"));
    }

    // ---------------------------------------------------------------- the status bar

    void statusBar()
    {
        using Tone = TransferTexts::Status::Tone;
        use("uk");
        TransferTexts::Status status = TransferTexts::status({}, 0);
        QCOMPARE(status.text, QStringLiteral("Готово"));
        QCOMPARE(status.button, QString());

        TransferTaskInfo running = newTask(TransferKind::Copy, QStringLiteral("C:/Відео/Літо"), QStringLiteral("D:/Архів"));
        running.id = 2;
        running.totalBytes = 100;
        running.doneBytes = 47;
        status = TransferTexts::status({running}, 0);
        QCOMPARE(status.text, QStringLiteral("Копіювання з «Відео»: 47%"));
        QCOMPARE(status.button, QString());

        TransferTaskInfo done = finished(TransferKind::Copy, {{ResultGroup::Done, 30}, {ResultGroup::KeptExisting, 20}});
        done.id = 3;
        QCOMPARE(TransferTexts::status({done}, 0).tone, Tone::Ready); // its result was seen
        status = TransferTexts::status({done}, 3);
        QCOMPARE(status.text, QStringLiteral("Скопійовано 30 з 50"));
        QCOMPARE(status.button, QStringLiteral("Переглянути"));
        QCOMPARE(status.task, 3);

        TransferTaskInfo failed = newTask(TransferKind::Copy, QStringLiteral("D:/Флешка-копія"), QStringLiteral("D:/Флешка-копія/x"));
        failed.id = 4;
        failed.state = TransferState::Failed;
        failed.problem = TransferProblem();
        failed.problem->kind = TransferProblem::Kind::IntoItself;
        failed.problem->path = QStringLiteral("D:/Флешка-копія");
        status = TransferTexts::status({running, failed}, 0); // the reason before the progress
        QCOMPARE(status.tone, Tone::Failed);
        QCOMPARE(status.text, QStringLiteral("Не скопійовано: «Флешка-копія» не можна скопіювати саму в себе"));
        QCOMPARE(status.button, QStringLiteral("Переглянути"));

        status = TransferTexts::status({running, failed, photographer()}, 0); // a question first
        QCOMPARE(status.tone, Tone::Waiting);
        QCOMPARE(status.text, QStringLiteral("Копіювання з «Маки» чекає: файли з однаковими іменами"));
        QCOMPARE(status.button, QStringLiteral("Вирішити"));
        QCOMPARE(status.task, 1);
        use("en");
        QCOMPARE(TransferTexts::status({photographer()}, 0).text,
                 QStringLiteral("Copying from “Маки” waits: files with the same names"));
    }

    // A name that looks like a placeholder stays as it is.
    void namesWithPercentSigns()
    {
        use("uk");
        TransferTaskInfo task = photographer();
        task.items.first().source = QStringLiteral("C:/%2/x");
        task.targetFolder = QStringLiteral("C:/%1");
        QCOMPARE(TransferTexts::row(task).what, QStringLiteral("1 папку, 50 файлів з «%2» у «%1»"));
    }

    // ---------------------------------------------------------------- delete (task 022)

private:
    static TransferTaskInfo deleting(qint64 files, qint64 folders, bool forGood = false)
    {
        TransferTaskInfo task = newTask(TransferKind::Delete, QStringLiteral("C:/Фото/Маки/a.jpg"),
                                        QStringLiteral("C:/Фото/Маки"));
        task.forGood = forGood;
        task.fileCount = files;
        task.folderCount = folders;
        task.totalFiles = task.totalObjects = files + folders;
        return task;
    }
    static TransferFailure stuck(const QString &path, platform::SystemErrorCause cause,
                                 TransferErrorKind kind = TransferErrorKind::CannotTrash)
    {
        TransferFailure failure;
        failure.item = {path, QStringLiteral("C:/Фото/Маки")};
        failure.kind = kind;
        failure.cause = cause;
        return failure;
    }

private slots:
    // Task 023: the pane status line.
    void selectionLine()
    {
        use("uk");
        const FileListModel::Selection files{12, 2, 48 * kMB + 200 * 1024};
        QCOMPARE(SelectionTexts::status(files, 340),
                 QStringLiteral("Вибрано 12 з 340 · ") + TransferTexts::size(files.bytes));
        QCOMPARE(SelectionTexts::toolTip(files), QStringLiteral("Розмір папок не враховано"));
        // Only folders: no size at all, not "0 Б".
        QCOMPARE(SelectionTexts::status({2, 2, 0}, 5), QStringLiteral("Вибрано 2 з 5"));
        QCOMPARE(SelectionTexts::status({1, 0, 0}, 5), QStringLiteral("Вибрано 1 з 5 · 0 Б"));
        QCOMPARE(SelectionTexts::toolTip({1, 0, 0}), QString());
        use("en");
        QCOMPARE(SelectionTexts::status({3, 0, 10}, 5), QStringLiteral("Selected 3 of 5 · 10 B"));
        QCOMPARE(SelectionTexts::toolTip(files), QStringLiteral("The size of folders is not counted"));
    }

    void deleteRows()
    {
        use("uk");
        TransferTaskInfo task = deleting(120, 1);
        task.doneFiles = 60;
        TransferTexts::Row row = TransferTexts::row(task);
        QCOMPARE(row.kind, QStringLiteral("Видалення"));
        QCOMPARE(row.what, QStringLiteral("1 папку, 120 файлів з «Маки» у Кошик"));
        QCOMPARE(row.percent, QStringLiteral("49%"));
        QCOMPARE(TransferTexts::status({task}, 0).text, QStringLiteral("Видалення з «Маки»: 49%"));
        task.forGood = true;
        QCOMPARE(TransferTexts::row(task).what, QStringLiteral("1 папку, 120 файлів з «Маки» назавжди"));
        QVERIFY(TransferTexts::rowKinds().contains(row.kind));
        use("en");
        QCOMPARE(TransferTexts::row(deleting(120, 1)).what,
                 QStringLiteral("1 folder, 120 files from “Маки” to the Trash"));
    }

    void deleteResults()
    {
        use("uk");
        TransferTaskInfo task = deleting(3, 1);
        task.state = TransferState::Done;
        task.groups[size_t(ResultGroup::Done)].files = 3;
        task.groups[size_t(ResultGroup::Done)].folders = 1;
        QCOMPARE(TransferTexts::result(task), QStringLiteral("Переміщено в Кошик: 3 файли і 1 папку"));
        QVERIFY(!TransferTexts::hasDetails(task));
        QCOMPARE(TransferTexts::row(task).kind, QStringLiteral("Видалено"));
        QCOMPARE(TransferTexts::row(task).what, QStringLiteral("4 з «Маки» у Кошик"));
        task.forGood = true;
        QCOMPARE(TransferTexts::result(task), QStringLiteral("Видалено назавжди: 3 файли і 1 папку"));
        use("en");
        QCOMPARE(TransferTexts::result(task), QStringLiteral("Deleted for good: 3 files and 1 folder"));
        task.groups[size_t(ResultGroup::Done)].files = 0;
        task.forGood = false;
        QCOMPARE(TransferTexts::result(task), QStringLiteral("Moved to the Trash: 1 folder"));
    }

    void deleteFailures()
    {
        use("uk");
        TransferTaskInfo task = deleting(1, 0);
        task.state = TransferState::Done;
        task.groups[size_t(ResultGroup::Failed)].files = 1;
        task.failures << stuck(QStringLiteral("C:/Фото/Маки/звіт.pdf"), platform::SystemErrorCause::InUse);
        TransferTexts::Status status = TransferTexts::status({task}, 0);
        QCOMPARE(status.text, QStringLiteral("Не видалено: «звіт.pdf» відкритий в іншій програмі"));
        QCOMPARE(status.button, QStringLiteral("Переглянути"));
        QCOMPARE(TransferTexts::row(task).kind, QStringLiteral("Не видалено"));
        // The file in the way inside a folder is the one named.
        task.failures.first().item.source = QStringLiteral("C:/Фото/Маки/Робота");
        task.failures.first().stuck = QStringLiteral("C:/Фото/Маки/Робота/договір.docx");
        QCOMPARE(TransferTexts::result(task),
                 QStringLiteral("Не видалено: «договір.docx» відкритий в іншій програмі"));
        // Some went, some did not.
        task.groups[size_t(ResultGroup::Done)].files = 4;
        task.totalObjects = 5;
        QCOMPARE(TransferTexts::result(task),
                 QStringLiteral("Переміщено в Кошик: 4 файли · Не видалено: «договір.docx» відкритий в іншій програмі"));
        task.failures << stuck(QStringLiteral("C:/Фото/Маки/b"), platform::SystemErrorCause::NoAccess);
        QCOMPARE(TransferTexts::result(task),
                 QStringLiteral("Переміщено в Кошик: 4 файли · Не видалено: 1: зайнято іншою програмою, 1: немає доступу"));
        for (const TransferErrorKind kind :
             {TransferErrorKind::CannotTrash, TransferErrorKind::CannotDelete, TransferErrorKind::NoTrash}) {
            QVERIFY(!TransferTexts::error(kind).isEmpty());
            QVERIFY(!TransferTexts::shortReason(stuck(QString(), platform::SystemErrorCause::Other, kind)).isEmpty());
        }
        QCOMPARE(TransferTexts::groupTitle(task, ResultGroup::Done), QStringLiteral("Переміщено в Кошик"));
        QCOMPARE(TransferTexts::groupTitle(task, ResultGroup::Cancelled), QStringLiteral("Не видалено: ви скасували"));
    }

    void deleteQuestions()
    {
        use("uk");
        DeleteRequest request;
        request.paths = {QStringLiteral("E:/a"), QStringLiteral("E:/b"), QStringLiteral("E:/c"), QStringLiteral("E:/d")};
        request.files = 3;
        request.folders = 1;
        request.forGood = true;
        request.hasTrash = false;
        QCOMPARE(FileActionTexts::deleteQuestion(request),
                 QStringLiteral("На «E:» немає Кошика. 3 файли і 1 папку буде <b>видалено назавжди</b>."));
        request.paths = {QStringLiteral("/media/usb/R&D.txt")};
        request.files = 1;
        request.folders = 0;
        QCOMPARE(FileActionTexts::deleteQuestion(request),
                 QStringLiteral("На цьому диску немає Кошика. Файл «R&amp;D.txt» буде <b>видалено назавжди</b>."));
        request.hasTrash = true;
        request.withShift = true;
        QCOMPARE(FileActionTexts::deleteQuestion(request),
                 QStringLiteral("Файл «R&amp;D.txt» буде <b>видалено назавжди</b>. Це не можна скасувати."));
    }

    void renameAndNewFolder()
    {
        use("uk");
        using enum NameProblem;
        QCOMPARE(FileActionTexts::nameProblem({Taken}), QStringLiteral("Така назва вже є в цій папці"));
        QCOMPARE(FileActionTexts::nameProblem({BadCharacter, QLatin1Char(':')}),
                 QStringLiteral("Символ «:» не можна використати в назві на цьому диску"));
        QCOMPARE(FileActionTexts::nameProblem({Empty}), QStringLiteral("Назва не може бути порожньою"));
        QVERIFY(FileActionTexts::nameProblem({}).isEmpty());
        for (const NameProblem problem : {Reserved, EndsWithDotOrSpace, TooLong})
            QVERIFY(!FileActionTexts::nameProblem({problem}).isEmpty());
        QCOMPARE(FileActionTexts::newFolderName(), QStringLiteral("Нова папка"));
        QCOMPARE(FileActionTexts::renamed(QStringLiteral("a%2"), QStringLiteral("b")),
                 QStringLiteral("Перейменовано: «a%2» → «b»"));
        FileActionResult refused;
        refused.cause = platform::SystemErrorCause::NoAccess;
        QCOMPARE(FileActionTexts::folderNotCreated(QStringLiteral("C:/Windows"), refused),
                 QStringLiteral("Папку не створено: немає доступу до «Windows»"));
        refused.cause = platform::SystemErrorCause::InUse;
        QCOMPARE(FileActionTexts::notRenamed(FileActionTexts::renameReason(QStringLiteral("a"), refused)),
                 QStringLiteral("Не перейменовано: «a» відкритий в іншій програмі"));
    }
};

QTEST_GUILESS_MAIN(TestTransferTexts)
#include "tst_transfer_texts.moc"
