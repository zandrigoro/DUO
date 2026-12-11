// Task 021: the words of the transfers (task rows, card, list windows, "Подробиці", status bar)
// are those of the approved mockup (docs/design/mockups/transfer-panel.dc.html), in Ukrainian
// and in English.

#include <QCoreApplication>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QTest>
#include <QTranslator>

#include "file_action_texts.h"
#include "selection_texts.h"
#include "text_fit.h"
#include "transfer_texts.h"
#include "transfers_panel_state.h"

using duo::app::FileAction;
using duo::app::FileActionTexts;
using duo::app::SelectionTexts;
using duo::app::TransfersPanelState;
using duo::app::FittedText;
using duo::app::fitText;
using duo::app::shortenedMiddle;
using duo::app::TextToFit;
using duo::app::TransferTexts;
using namespace duo::core;
using Outcome = ConflictOutcome;

namespace {

// The groups of a copy or a move: the last one is of a Delete only.
constexpr int kTransferGroups = int(ResultGroup::DeletedForGood);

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
        if (group == ResultGroup::Cancelled)
            task.state = TransferState::Cancelled;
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

// A line compared whole: QCOMPARE cuts long texts in its message.
#define TEXT_IS(actual, expected)                                                                          \
    do {                                                                                                   \
        const QString got_ = (actual);                                                                     \
        const QString want_ = (expected);                                                                  \
        QVERIFY2(got_ == want_, qUtf8Printable(QStringLiteral("\n   got: %1\n  want: %2").arg(got_, want_))); \
    } while (false)

class TestTransferTexts : public QObject
{
    Q_OBJECT

private:
    QTranslator m_translator;

    void use(const char *language)
    {
        QCoreApplication::removeTranslator(&m_translator);
        // The numbers follow the language too: "11,446" and "11 446" (task 033).
        QLocale::setDefault(QLocale(QLatin1String(language)));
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
                     "[Зберегти обидва] 20 файлів з однаковими іменами скопіюються як «назва (2)». Наявні лишаться без змін.",
                     "[Окремою папкою] Усі 50 файлів скопіюються в нову папку «9.12.2026 (2)». Наявна папка не зміниться.",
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
                     "[Keep both] 20 files with the same names will be copied as “name (2)”. The existing ones stay unchanged.",
                     "[As a separate folder] All 50 files will be copied to the new folder “9.12.2026 (2)”. "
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
        QCOMPARE(card.choices[2].text, QStringLiteral("20 файлів з однаковими іменами перемістяться як «назва (2)». "
                                                      "Наявні лишаться без змін."));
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
                     "5000 файлів точно такі самі (назва, розмір і дата): їх не буде скопійовано",
                     "40 файлів мають назви, яких там ще немає",
                     "Що зробити?",
                     "[Пропустити] 12 файлів з однаковими іменами не будуть копіюватися.",
                     "[Замінити] 12 файлів з однаковими іменами будуть замінені, навіть 3, що там новіші. "
                     "Старі підуть у Кошик.",
                     "[Зберегти обидва] 12 файлів з однаковими іменами скопіюються як «назва (2)». "
                     "Наявні лишаться без змін.",
                     "[Замінити лише старіші] Будуть замінені 9, що там старіші. 3 новіші лишаться.",
                 }));
        QCOMPARE(card.facts[1].link, TransferTexts::Fact::Link::None);
        use("en");
        QCOMPARE(lines(TransferTexts::card(backup())),
                 (QStringList{
                     "“Фото” on drive D: already has a copy. Compared with it:",
                     "12 files with the same names but another size or date: 9 newer here, 3 newer there",
                     "5000 files exactly the same (name, size and date): they will not be copied",
                     "40 files have names that are not there yet",
                     "What to do?",
                     "[Skip] 12 files with the same names will not be copied.",
                     "[Replace] 12 files with the same names will be replaced, even 3 newer there. "
                     "The old ones go to the Trash.",
                     "[Keep both] 12 files with the same names will be copied as “name (2)”. "
                     "The existing ones stay unchanged.",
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
                                  "[Зберегти обидва] Новий скопіюється як «звіт (2).pdf».",
                              }));
        use("en");
        QCOMPARE(lines(TransferTexts::card(oneFile())),
                 (QStringList{
                     "The file “звіт.pdf” is already in “Documents”",
                     "What to do?",
                     "[Skip] The file will not be copied. The existing one stays.",
                     "[Replace] The existing file will be replaced. The old one goes to the Trash.",
                     "[Keep both] The new one will be copied as “звіт (2).pdf”.",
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
                     "[Зберегти обидва] 15 файлів з однаковими іменами скопіюються як «назва (2)». "
                     "Інші 5 — як ви вибрали окремо.",
                     "[Окремою папкою] Усі 50 файлів скопіюються в нову папку «9.12.2026 (2)». Наявна папка не зміниться. "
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
                     "1 скопіюються як «назва (2)». Також скопіюються 30 з новими назвами.",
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
                 QStringLiteral("Усі 52 файли скопіюються в нові папки поруч із наявними. Наявні не зміняться."));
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
        TEXT_IS(row.text, QStringLiteral("Копіювання з «Маки» у «Мальви»: чекає на ваше рішення"));
        QCOMPARE(row.text.left(row.places), QStringLiteral("Копіювання з «Маки» у «Мальви»"));
        QCOMPARE(row.names, (QStringList{QStringLiteral("«Маки»"), QStringLiteral("«Мальви»")}));
        QVERIFY(row.coloured);
        QCOMPARE(row.accent(), row.text.size()); // the whole sentence
        QCOMPARE(row.bytes, TransferTexts::size(0) + QStringLiteral(" з ") + TransferTexts::size(15 * kMB));
        QCOMPARE(row.percent, QStringLiteral("0%"));
        TEXT_IS(TransferTexts::row(photographer(TransferKind::Copy, false)).text,
                 QStringLiteral("Копіювання з «Маки» у «Мальви» (диск E:): чекає на ваше рішення"));

        TransferTaskInfo running = newTask(TransferKind::Copy, QStringLiteral("C:/Відео/x"), QStringLiteral("D:/Архів"));
        running.folderCount = 4;
        running.fileCount = 24;
        row = TransferTexts::row(running);
        TEXT_IS(row.text, QStringLiteral("Копіювання з «Відео» у «Архів»: 4 папки, 24 файли"));
        QVERIFY(!row.coloured);
        QCOMPARE(row.accent(), 0);
        running.counting = true;
        TEXT_IS(TransferTexts::row(running).text, QStringLiteral("Копіювання з «Відео» у «Архів»: підрахунок файлів…"));
        running.counting = false;
        running.state = TransferState::Queued;
        TEXT_IS(TransferTexts::row(running).text, QStringLiteral("Копіювання з «Відео» у «Архів»: чекає своєї черги"));

        TransferTaskInfo queued = newTask(TransferKind::Move, QStringLiteral("C:/Telegram Desktop/x"),
                                          QStringLiteral("C:/Users/AZ/Архів"));
        queued.state = TransferState::Queued;
        queued.counting = true;
        queued.folderCount = 1;
        queued.fileCount = 67;
        queued.waitsForFolders = true;
        row = TransferTexts::row(queued);
        TEXT_IS(row.text,
                 QStringLiteral("Переміщення з «Telegram Desktop» у «Архів»: 1 папка, 67 файлів, чекає, поки звільниться «Архів»"));
        QCOMPARE(row.tail, 0); // at work the counts go first when there is no room

        use("en");
        TEXT_IS(TransferTexts::row(photographer()).text,
                 QStringLiteral("Copying from “Маки” to “Мальви”: waiting for your decision"));
        TEXT_IS(TransferTexts::row(photographer(TransferKind::Copy, false)).text,
                QStringLiteral("Copying from “Маки” to “Мальви” (disk E:): waiting for your decision"));
        running.state = TransferState::Running;
        TEXT_IS(TransferTexts::row(running).text, QStringLiteral("Copying from “Відео” to “Архів”: 4 folders, 24 files"));
        running.state = TransferState::Queued;
        TEXT_IS(TransferTexts::row(running).text, QStringLiteral("Copying from “Відео” to “Архів”: waiting for its turn"));
        running.state = TransferState::Running;
        running.counting = true;
        TEXT_IS(TransferTexts::row(running).text, QStringLiteral("Copying from “Відео” to “Архів”: counting files…"));
        TEXT_IS(TransferTexts::row(queued).text,
                 QStringLiteral("Moving from “Telegram Desktop” to “Архів”: 1 folder, 67 files, waiting until “Архів” is free"));
    }

    // Files that are only in the cloud: the line says why it is slow (task 029).
    void downloadingRows()
    {
        TransferTaskInfo task = newTask(TransferKind::Copy, QStringLiteral("C:/OneDrive/Фото"), QStringLiteral("D:/Архів"));
        task.fileCount = 3;
        task.totalBytes = 2400 * kMB;
        task.doneBytes = 1200 * kMB;
        task.secondsLeft = 180;
        task.downloadsFrom = QStringLiteral("OneDrive");
        use("uk");
        TransferTexts::Row row = TransferTexts::row(task);
        TEXT_IS(row.text, QStringLiteral("Копіювання з «OneDrive» у «Архів»: 3 файли, завантажуються з OneDrive"));
        QCOMPARE(row.text.left(row.places), QStringLiteral("Копіювання з «OneDrive» у «Архів»"));
        QCOMPARE(row.bytes, TransferTexts::size(1200 * kMB) + QStringLiteral(" з ") + TransferTexts::size(2400 * kMB));
        QCOMPARE(row.left, QStringLiteral("ще ~3 хв"));
        QCOMPARE(TransferTexts::status({task}, 0).row.text, row.text);

        TransferTaskInfo queued = newTask(TransferKind::Move, QStringLiteral("C:/x/y"), QStringLiteral("D:/Архів"));
        queued.id = 2;
        queued.state = TransferState::Queued;
        QCOMPARE(TransferTexts::status({task, queued}, 0).row.text,
                 QStringLiteral("Копіювання з «OneDrive» у «Архів»: 3 файли, завантажуються з OneDrive; ще 1 завдання чекає"));

        task.downloadsFrom = QString(); // the system does not know the name
        QVERIFY(TransferTexts::row(task).text.endsWith(QStringLiteral(": 3 файли, завантажуються з хмари")));
        use("en");
        TEXT_IS(TransferTexts::row(task).text,
                 QStringLiteral("Copying from “OneDrive” to “Архів”: 3 files, downloading from the cloud"));
        task.downloadsFrom = QStringLiteral("OneDrive");
        TEXT_IS(TransferTexts::row(task).text,
                 QStringLiteral("Copying from “OneDrive” to “Архів”: 3 files, downloading from OneDrive"));
        task.state = TransferState::Paused;
        TEXT_IS(TransferTexts::row(task).text, QStringLiteral("Copying from “OneDrive” to “Архів”: 3 files, paused"));
    }

    // Very many objects that nobody has looked at yet: files or folders is not known (task 029).
    void kindsNotKnown()
    {
        TransferTaskInfo task = newTask(TransferKind::Copy, QStringLiteral("C:/a/b"), QStringLiteral("D:/c"));
        task.kindsKnown = false;
        use("uk");
        for (const auto &[count, text] : {std::pair{101, "101 об'єкт"}, {102, "102 об'єкти"}, {105, "105 об'єктів"}}) {
            task.fileCount = count;
            QVERIFY2(TransferTexts::row(task).text.endsWith(QString::fromUtf8(text)), qPrintable(TransferTexts::row(task).text));
        }
        use("en");
        TEXT_IS(TransferTexts::row(task).text, QStringLiteral("Copying from “a” to “c”: 105 objects"));
    }

    // Every result of the mockup, word for word (task 024), by the rule of task 033: what happened ·
    // from where to where · numbers · one reason (several: how many).
    void results_data()
    {
        using G = ResultGroup;
        using Groups = QList<std::pair<ResultGroup, qint64>>;
        QTest::addColumn<int>("kind");
        QTest::addColumn<Groups>("groups");
        QTest::addColumn<QString>("line");
        QTest::addColumn<bool>("details");
        const int copy = int(TransferKind::Copy);
        const int move = int(TransferKind::Move);
        QTest::newRow("separate") << copy << Groups{{G::Separate, 50}}
                                  << "Скопійовано з «Маки» у нову папку «9.12.2026 (2)»: 50 файлів" << false;
        QTest::newRow("replace") << copy << Groups{{G::Done, 30}, {G::ReplacedToTrash, 20}}
                                 << "Скопійовано з «Маки» у «Мальви»: 50 файлів, 20 замінено, старі переміщено в Кошик" << true;
        QTest::newRow("replace, no Trash")
            << copy << Groups{{G::Done, 30}, {G::ReplacedDeleted, 20}}
            << "Скопійовано з «Маки» у «Мальви»: 50 файлів, 20 замінено, старі видалено назавжди" << true;
        QTest::newRow("skip") << copy << Groups{{G::Done, 30}, {G::KeptExisting, 20}}
                              << "Скопійовано з «Маки» у «Мальви» 30 файлів з 50: решту 20 ви пропустили" << true;
        QTest::newRow("both") << copy << Groups{{G::Done, 30}, {G::Numbered, 20}}
                              << "Скопійовано з «Маки» у «Мальви»: 50 файлів, 20 як «назва (2)»" << true;
        QTest::newRow("backup, older")
            << copy << Groups{{G::Done, 40}, {G::ReplacedOlderToTrash, 9}, {G::ExistingNewer, 3}, {G::AlreadyThere, 5000}}
            << "Скопійовано з «Маки» у «Мальви» 49 файлів з 5\u2009052: решту 5\u2009003 не скопійовано, з двох різних причин"
            << true;
        QTest::newRow("backup, skip")
            << copy << Groups{{G::Done, 40}, {G::KeptExisting, 12}, {G::AlreadyThere, 5000}}
            << "Скопійовано з «Маки» у «Мальви» 40 файлів з 5\u2009052: решту 5\u2009012 не скопійовано, з двох різних причин"
            << true;
        QTest::newRow("backup, replace")
            << copy << Groups{{G::Done, 40}, {G::ReplacedToTrash, 12}, {G::AlreadyThere, 5000}}
            << "Скопійовано з «Маки» у «Мальви» 52 файли з 5\u2009052: решта 5\u2009000 там уже є" << true;
        QTest::newRow("backup, both") << copy << Groups{{G::Done, 40}, {G::Numbered, 12}, {G::AlreadyThere, 5000}}
                                      << "Скопійовано з «Маки» у «Мальви» 52 файли з 5\u2009052: решта 5\u2009000 там уже є"
                                      << true;
        QTest::newRow("all new") << copy << Groups{{G::Done, 250}} << "Скопійовано з «Маки» у «Мальви»: 250 файлів" << false;
        QTest::newRow("moved") << move << Groups{{G::Done, 250}} << "Переміщено з «Маки» у «Мальви»: 250 файлів" << false;
        QTest::newRow("all skipped") << copy << Groups{{G::KeptExisting, 20}}
                                     << "Нічого не скопійовано з «Маки» у «Мальви»: ви їх пропустили" << true;
        QTest::newRow("all the same") << copy << Groups{{G::AlreadyThere, 396}}
                                      << "Нічого не скопійовано з «Маки» у «Мальви»: усе вже є, точно таке саме" << true;
        QTest::newRow("cancelled") << copy << Groups{{G::Cancelled, 24}} << "Скасовано копіювання з «Маки» у «Мальви»"
                                   << false;
        QTest::newRow("cancelled later") << copy << Groups{{G::Done, 19}, {G::Cancelled, 5}}
                                         << "Скасовано копіювання з «Маки» у «Мальви»: встигло скопіюватися 19 з 24" << true;
        QTest::newRow("moved, cancelled") << move << Groups{{G::Done, 19}, {G::Cancelled, 5}}
                                          << "Скасовано переміщення з «Маки» у «Мальви»: встигло переміститися 19 з 24" << true;
    }
    void results()
    {
        using Groups = QList<std::pair<ResultGroup, qint64>>;
        QFETCH(int, kind);
        QFETCH(Groups, groups);
        QFETCH(QString, line);
        QFETCH(bool, details);
        line.replace(QStringLiteral("\\u2009"), QString(QChar(0x2009)));
        use("uk");
        TransferTaskInfo task = finished(TransferKind(kind), groups);
        task.folderCount = 1;
        if (task.group(ResultGroup::Separate).objects() > 0)
            task.separateFolders << QStringLiteral("9.12.2026 (2)");
        TEXT_IS(TransferTexts::result(task), line);
        QVERIFY(!TransferTexts::resultLine(task).coloured); // no accent: nothing failed
        QCOMPARE(TransferTexts::hasDetails(task), details);
        const TransferTexts::Row row = TransferTexts::row(task);
        QCOMPARE(row.details, details);
        TEXT_IS(row.text, line); // the panel row says the same
        // None of these is a failure: not red, also with nothing done (024-fix-1).
        QCOMPARE(row.state, TransferTexts::State::Done);
        QVERIFY(!row.coloured);
    }

    // Whatever comes together: one line, never a zero, never "Готово" alone, always why (task 024);
    // one reason or how many, never an arrow, the accent only for a failure (task 033).
    void everyResultSaysWhy()
    {
        static const QRegularExpression zero(QStringLiteral("(^|[^0-9])0([^0-9]|$)"));
        for (const char *language : {"uk", "en"}) {
            use(language);
            for (const TransferKind kind : {TransferKind::Copy, TransferKind::Move}) {
                for (unsigned set = 1; set < (1u << kTransferGroups); ++set) {
                    QList<std::pair<ResultGroup, qint64>> groups;
                    for (int g = 0; g < kTransferGroups; ++g) {
                        if (set & (1u << g))
                            groups.append({ResultGroup(g), 1 + (g + set) % 3});
                    }
                    if (groups.size() > 4)
                        continue;
                    TransferTaskInfo task = finished(kind, groups);
                    if (set & (1u << int(ResultGroup::Cancelled)))
                        task.state = TransferState::Cancelled;
                    TransferFailure failure;
                    failure.item = {QStringLiteral("C:/Фото/Маки/x.jpg"), QString()};
                    failure.cause = platform::SystemErrorCause::NoAccess;
                    task.failures.fill(failure, task.group(ResultGroup::Failed).objects());
                    const TransferTexts::Line line = TransferTexts::resultLine(task);
                    const QByteArray seen = line.text.toUtf8();
                    QVERIFY2(!line.text.isEmpty() && !line.text.contains(zero), seen.constData());
                    QCOMPARE(line.coloured, task.state != TransferState::Cancelled && task.hasFailed());
                    QVERIFY2(!line.text.contains(QChar(0x00B7)), seen.constData()); // "·" only before the links
                    QVERIFY2(!line.text.contains(QChar(0x2192)), seen.constData());
                    TEXT_IS(TransferTexts::row(task).text, line.text);
                    QVERIFY2(!line.text.contains(QStringLiteral("Готово")) && !line.text.contains(QLatin1Char('\n')),
                             seen.constData());
                    QVERIFY2(!line.text.contains(QLatin1Char('%')) && !line.text.endsWith(QLatin1Char(' ')),
                             seen.constData());
                    if (task.doneObjects() < task.totalObjects && task.state != TransferState::Cancelled)
                        QVERIFY2(line.text.contains(QStringLiteral(": ")) || line.text.contains(QStringLiteral(", ")),
                                 seen.constData());
                    // Several reasons are counted in the line and listed in "Подробиці".
                    if (TransferTexts::resultLine(task).text.contains(QRegularExpression(QStringLiteral("(різних причин|different reasons)"))))
                        QVERIFY2(TransferTexts::hasDetails(task), seen.constData());
                }
            }
        }
    }

    // One object is named.
    void oneObject()
    {
        use("uk");
        const auto one = [](TransferKind kind, ResultGroup group) {
            TransferTaskInfo task = newTask(kind, QStringLiteral("C:/Завантаження/звіт.pdf"), QStringLiteral("C:/Documents"));
            task.state = TransferState::Done;
            task.fileCount = task.totalObjects = 1;
            task.groups[size_t(group)].files = 1;
            return task;
        };
        TransferTaskInfo task = one(TransferKind::Copy, ResultGroup::Done);
        const QString route = QStringLiteral("«звіт.pdf» з «Завантаження» у «Documents»");
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Скопійовано ") + route);
        QVERIFY(!TransferTexts::hasDetails(task));
        task = one(TransferKind::Copy, ResultGroup::ReplacedToTrash);
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Скопійовано ") + route + QStringLiteral(": старий переміщено в Кошик"));
        use("en");
        TEXT_IS(TransferTexts::result(task),
                QStringLiteral("Copied “звіт.pdf” from “Завантаження” to “Documents”: the old one was moved to the Trash"));
        TransferTaskInfo many = finished(TransferKind::Copy, {{ResultGroup::Done, 30}, {ResultGroup::ReplacedDeleted, 20}});
        TEXT_IS(TransferTexts::result(many),
                QStringLiteral("Copied from “Маки” to “Мальви”: 50 files, 20 replaced, the old ones were deleted for good"));
        many = finished(TransferKind::Copy, {{ResultGroup::Done, 30}, {ResultGroup::ReplacedToTrash, 20}});
        TEXT_IS(TransferTexts::result(many),
                QStringLiteral("Copied from “Маки” to “Мальви”: 50 files, 20 replaced, the old ones were moved to the Trash"));
        use("uk");
        QVERIFY(!TransferTexts::hasDetails(task)); // the line says it all
        task = one(TransferKind::Copy, ResultGroup::KeptExisting);
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Не скопійовано ") + route + QStringLiteral(": ви його пропустили"));
        task = one(TransferKind::Copy, ResultGroup::Numbered);
        task.numberedNames << QStringLiteral("звіт (2).pdf");
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Скопійовано ") + route + QStringLiteral(": як «звіт (2).pdf»"));
        task = one(TransferKind::Copy, ResultGroup::AlreadyThere);
        TEXT_IS(TransferTexts::result(task),
                 QStringLiteral("Не скопійовано ") + route + QStringLiteral(": там уже є такий самий"));
        task = one(TransferKind::Move, ResultGroup::SameRemoved);
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Переміщено ") + route
                                                  + QStringLiteral(": такий самий файл уже був там, зайву копію прибрано"));
        // F5 with the same folder in both panes.
        task = one(TransferKind::Copy, ResultGroup::Done);
        task.items.first().beside = true;
        task.publishedNames << QStringLiteral("звіт (2).pdf");
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Скопійовано «звіт.pdf» як «звіт (2).pdf» у «Documents»"));
        use("en");
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Copied “звіт.pdf” as “звіт (2).pdf” in “Documents”"));
        QCOMPARE(TransferTexts::cancelledCopying(), QStringLiteral("Cancelled copying"));
        use("uk");
        QCOMPARE(TransferTexts::cancelledCopying(), QStringLiteral("Скасовано копіювання")); // Escape in the F5 name box
        QCOMPARE(TransferTexts::nothingMoved(TransferTexts::sameFolder()), QStringLiteral("Нічого не переміщено: це та сама папка"));
    }

    // Task 033: one rule for every result line, the author's examples word for word.
    void resultRule()
    {
        use("uk");
        const QChar thin(0x2009);
        QCOMPARE(TransferTexts::count(1133750), QStringLiteral("1") + thin + QStringLiteral("133") + thin + QStringLiteral("750"));
        QCOMPARE(TransferTexts::count(999), QStringLiteral("999"));
        QCOMPARE(TransferTexts::count(1000), QStringLiteral("1") + thin + QStringLiteral("000"));
        QCOMPARE(TransferTexts::objectCount(0, 11446), QStringLiteral("11") + thin + QStringLiteral("446 файлів"));
        const auto noAccess = [](const QString &path, platform::SystemErrorCause cause = platform::SystemErrorCause::NoAccess) {
            TransferFailure failure;
            failure.item = {path, QString()};
            failure.cause = cause;
            return failure;
        };
        const auto copy = [](const QString &from, const QString &to, const QList<std::pair<ResultGroup, qint64>> &groups) {
            TransferTaskInfo task = finished(TransferKind::Copy, groups);
            task.targetFolder = to;
            task.items = {TransferItem{from + QStringLiteral("/a"), to}, TransferItem{from + QStringLiteral("/b"), to}};
            return task;
        };

        // The screenshot that started it: copied into its own subfolder, then cancelled. What
        // happened is the cancel: no colour, no "Скопійовано", the reasons in "Подробиці".
        TransferTaskInfo task = copy(QStringLiteral("C:/Temp"), QStringLiteral("C:/Temp/1111111111111111111111111"),
                                     {{ResultGroup::Done, 11446}, {ResultGroup::IntoItself, 1}, {ResultGroup::Cancelled, 1122303}});
        QCOMPARE(task.state, TransferState::Cancelled);
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Скасовано копіювання з «Temp» у «1111111111111111111111111»: "
                                                            "встигло скопіюватися 11") + thin + QStringLiteral("446 з 1") + thin
                                                 + QStringLiteral("133") + thin + QStringLiteral("750"));
        QVERIFY(!TransferTexts::resultLine(task).coloured);
        QVERIFY(TransferTexts::hasDetails(task));
        QVERIFY(!TransferTexts::row(task).coloured);
        QCOMPARE(TransferTexts::status({task}, task.id).state, TransferTexts::State::Done); // not the colour of failures
        use("en");
        QCOMPARE(TransferTexts::count(1133750), QStringLiteral("1,133,750"));
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Cancelled copying from “Temp” to “1111111111111111111111111”: "
                                                            "11,446 of 1,133,750 were copied"));
        use("uk");

        // Nothing failed: what was done of all, and the one reason for the rest.
        task = copy(QStringLiteral("C:/Фото"), QStringLiteral("D:/Архів"), {{ResultGroup::Done, 137}, {ResultGroup::AlreadyThere, 113}});
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Скопійовано з «Фото» у «Архів» 137 файлів з 250: решта 113 там уже є"));
        QVERIFY(TransferTexts::hasDetails(task));
        QVERIFY(!TransferTexts::resultLine(task).coloured);
        use("en");
        TEXT_IS(TransferTexts::result(task),
                QStringLiteral("Copied 137 of 250 files from “Фото” to “Архів”: the other 113 are already there"));
        use("uk");

        // A failure, one reason: the whole sentence in the accent.
        task = copy(QStringLiteral("C:/Фото"), QStringLiteral("D:/Архів"), {{ResultGroup::Done, 37}, {ResultGroup::Failed, 3}});
        task.failures << noAccess(QStringLiteral("C:/Фото/Зміна"));
        TransferTexts::Line line = TransferTexts::resultLine(task);
        TEXT_IS(line.text, QStringLiteral("Не скопійовано з «Фото» у «Архів» 3 файли з 40: немає доступу до «Зміна»"));
        QVERIFY(line.coloured);
        QVERIFY(TransferTexts::hasDetails(task));
        TransferTexts::Row row = TransferTexts::row(task);
        TEXT_IS(row.text, line.text);
        QCOMPARE(row.accent(), row.text.size());
        QCOMPARE(TransferTexts::status({task}, task.id).state, TransferTexts::State::Failed);
        use("en");
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Could not copy 3 of 40 files from “Фото” to “Архів”: no access to “Зміна”"));
        use("uk");

        // Two reasons: counted, never glued with a comma; they are in "Подробиці".
        task = copy(QStringLiteral("C:/Звіти"), QStringLiteral("E:/Флешка"), {{ResultGroup::Done, 11}, {ResultGroup::Failed, 1}});
        task.failures << noAccess(QStringLiteral("C:/Звіти/a")) << noAccess(QStringLiteral("C:/Звіти/b"))
                      << noAccess(QStringLiteral("C:/Звіти/c"), platform::SystemErrorCause::DiskFull);
        line = TransferTexts::resultLine(task);
        TEXT_IS(line.text, QStringLiteral("Не скопійовано з «Звіти» у «Флешка» 1 файл з 12, з двох різних причин"));
        QVERIFY(line.coloured);
        QVERIFY(TransferTexts::hasDetails(task));
        use("en");
        TEXT_IS(TransferTexts::result(task),
                QStringLiteral("Could not copy 1 of 12 files from “Звіти” to “Флешка”, for two different reasons"));
        use("uk");
        task.groups[size_t(ResultGroup::KeptExisting)].files = 5; // and the user skipped some
        task.totalObjects += 5;
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Не скопійовано з «Звіти» у «Флешка» 6 файлів з 17, з трьох різних причин"));

        // A cancel and a failure together: the cancel is what happened; the failure is in "Подробиці".
        task = copy(QStringLiteral("C:/Фото"), QStringLiteral("D:/Архів"),
                    {{ResultGroup::Done, 5}, {ResultGroup::Failed, 1}, {ResultGroup::Cancelled, 6}});
        task.failures << noAccess(QStringLiteral("C:/Фото/a"));
        line = TransferTexts::resultLine(task);
        TEXT_IS(line.text, QStringLiteral("Скасовано копіювання з «Фото» у «Архів»: встигло скопіюватися 5 з 12"));
        QVERIFY(!line.coloured);
        QVERIFY(TransferTexts::hasDetails(task));
        QVERIFY(!TransferTexts::row(task).coloured);
        QVERIFY(TransferTexts::status({task}, task.id).close); // the failure can still be seen and dismissed
        use("en");
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Cancelled copying from “Фото” to “Архів”: 5 of 12 were copied"));
        use("uk");

        // The same for the other verbs.
        task.kind = TransferKind::Move;
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Скасовано переміщення з «Фото» у «Архів»: встигло переміститися 5 з 12"));
        task.kind = TransferKind::Delete;
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Скасовано видалення з «Архів»: встигло видалитися 5 з 12"));
        task.state = TransferState::Done;
        task.groups[size_t(ResultGroup::Cancelled)].files = 0;
        task.totalObjects = 6;
        QVERIFY(TransferTexts::resultLine(task).coloured);
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Не видалено з «Архів» 1 файл з 6: немає доступу до «a»"));
    }

    // The folder is there with everything exactly the same (task 024).
    void identicalCard()
    {
        use("uk");
        TransferTaskInfo task = newTask(TransferKind::Copy, QStringLiteral("C:/Users/AZ/03"), QStringLiteral("C:/Users/AZ/7777"));
        task.state = TransferState::DecisionNeeded;
        TransferQuestion question;
        question.identical = true;
        ConflictFolder folder;
        folder.source = QStringLiteral("C:/Users/AZ/03");
        folder.targetPath = QStringLiteral("C:/Users/AZ/7777/03");
        folder.separateName = QStringLiteral("03 (2)");
        folder.sameFiles = folder.existingFiles = folder.incomingFiles = 396;
        question.folders << folder;
        task.question = question;
        const TransferTexts::Card card = TransferTexts::card(task);
        QCOMPARE(lines(card),
                 (QStringList{"Папка «03» вже є в «7777», і все в ній точно таке саме (396 файлів: назва, розмір і дата).",
                              "Що зробити?",
                              "[Окремою папкою] Скопіюється друга копія як нова папка «03 (2)». Наявна не зміниться.",
                              "[Пропустити] Нічого не копіюватиметься: усе вже є."}));
        QCOMPARE(outcomes(card), (QList{Outcome::Separate, Outcome::Existing}));
        QCOMPARE(card.note, QStringLiteral("Якщо в папці є хоч щось нове чи інше, буде звичайна картка."));
        const TransferTexts::Status status = TransferTexts::status({task}, 0);
        QVERIFY(status.columns);
        QCOMPARE(status.row.text, QStringLiteral("Копіювання з «AZ» у «7777»: чекає на ваше рішення"));
    }

    void failedRows()
    {
        use("uk");
        TransferTaskInfo task = finished(TransferKind::Copy, {{ResultGroup::Done, 248}, {ResultGroup::Failed, 2}});
        TransferFailure failure;
        failure.cause = platform::SystemErrorCause::NoAccess;
        task.failures = {failure, failure};
        TransferTexts::Row row = TransferTexts::row(task);
        TEXT_IS(row.text, QStringLiteral("Не скопійовано з «Маки» у «Мальви» 2 файли з 250: немає доступу"));
        QCOMPARE(row.text.left(row.places), QStringLiteral("Не скопійовано з «Маки» у «Мальви»"));
        QCOMPARE(row.text.right(row.tail), QStringLiteral("немає доступу"));
        QVERIFY(row.coloured);
        QCOMPARE(row.accent(), row.text.size());
        QVERIFY(row.details);
        TEXT_IS(TransferTexts::result(task), row.text);
        failure.cause = platform::SystemErrorCause::InUse;
        task.failures << failure;
        QCOMPARE(TransferTexts::failureReasons(task, false), (QStringList{QStringLiteral("немає доступу"), QStringLiteral("зайнято іншою програмою")}));

        // It did not start: a name, not a path; the path is the tooltip.
        task = newTask(TransferKind::Copy, QStringLiteral("D:/Різне/Флешка-копія"), QStringLiteral("D:/Різне/Флешка-копія/x"));
        task.state = TransferState::Failed;
        task.folderCount = 1;
        task.problem = TransferProblem();
        task.problem->kind = TransferProblem::Kind::IntoItself;
        task.problem->path = QStringLiteral("D:/Флешка-копія");
        row = TransferTexts::row(task);
        TEXT_IS(row.text, QStringLiteral("Не вдалося скопіювати з «Різне» у «x»: папку «Флешка-копія» не можна скопіювати в саму себе"));
        QVERIFY(row.coloured);
        QVERIFY(row.toolTip.contains(QLatin1String("D:")));
        QVERIFY(!row.details);
        task.problem->kind = TransferProblem::Kind::TargetMissing;
        TEXT_IS(TransferTexts::row(task).text, QStringLiteral("Не вдалося скопіювати з «Різне» у «x»: папки «Флешка-копія» вже немає"));
        task.problem->kind = TransferProblem::Kind::NotEnoughSpace;
        task.problem->neededBytes = 12 * 1024 * kMB;
        const QString line = TransferTexts::result(task);
        QVERIFY2(line.startsWith(QStringLiteral("Не вдалося скопіювати з «Різне» у «x»: не вистачає місця на D: (потрібно ")),
                 qPrintable(line));
        use("en");
        task.problem->kind = TransferProblem::Kind::IntoItself;
        TEXT_IS(TransferTexts::result(task),
                 QStringLiteral("Could not copy from “Різне” to “x”: the folder “Флешка-копія” cannot be copied into itself"));

        // Into a folder of the same name inside it: the name is said once, as the target (task 033).
        use("uk");
        task = newTask(TransferKind::Copy, QStringLiteral("D:/e/Флешка-копія"), QStringLiteral("D:/e/Флешка-копія/Флешка-копія"));
        task.state = TransferState::Failed;
        task.folderCount = 1;
        task.problem = TransferProblem();
        task.problem->kind = TransferProblem::Kind::IntoItself;
        task.problem->path = QStringLiteral("D:/e/Флешка-копія");
        TEXT_IS(TransferTexts::result(task),
                 QStringLiteral("Не вдалося скопіювати з «e» у «Флешка-копія»: папку не можна скопіювати в саму себе"));
    }

    // ---------------------------------------------------------------- "Подробиці"

    void groupNames()
    {
        use("uk");
        TransferTaskInfo task = finished(TransferKind::Copy, {});
        task.separateFolders << QStringLiteral("9.12.2026 (2)");
        const QStringList copied{
            "Скопійовано як нові",
            "Переміщено: такі самі вже були, зайві копії прибрано", // only a move has it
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
            "Не скопійовано: папку не можна скопіювати в саму себе",
            "Не скопійовано: ви скасували",
            "Не скопійовано: помилка",
        };
        QCOMPARE(copied.size(), kTransferGroups);
        for (const char *language : {"uk", "en"}) {
            use(language);
            QSet<QString> titles;
            for (const TransferKind kind : {TransferKind::Copy, TransferKind::Move}) {
                task.kind = kind;
                for (int g = 0; g < kTransferGroups; ++g) {
                    const QString title = TransferTexts::groupTitle(task, ResultGroup(g));
                    titles << title;
                    if (qstrcmp(language, "uk") != 0)
                        continue;
                    QString expected = copied[g];
                    if (kind == TransferKind::Move)
                        expected.replace(QStringLiteral("скопіювати"), QStringLiteral("перемістити"))
                            .replace(QStringLiteral("Скопійовано"), QStringLiteral("Переміщено"))
                            .replace(QStringLiteral("Не скопійовано"), QStringLiteral("Не переміщено"));
                    QCOMPARE(title, expected);
                }
            }
            QCOMPARE(titles.size(), 2 * kTransferGroups - 2); // "Збережено обидва" is one for both, and the removed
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
        using State = TransferTexts::State;
        use("uk");
        TransferTexts::Status status = TransferTexts::status({}, 0);
        QCOMPARE(status.state, State::Idle);
        QVERIFY(status.line.text.isEmpty() && !status.columns); // no "Готово"

        // One task: the columns of its row.
        TransferTaskInfo running = newTask(TransferKind::Copy, QStringLiteral("C:/Відео/Літо"), QStringLiteral("D:/Архів"));
        running.id = 2;
        running.fileCount = 812;
        running.folderCount = 3;
        running.totalBytes = 100;
        running.doneBytes = 47;
        running.secondsLeft = 125;
        status = TransferTexts::status({running}, 0);
        const TransferTexts::Row row = TransferTexts::row(running);
        QVERIFY(status.columns);
        QCOMPARE(status.state, State::Running);
        QCOMPARE(status.active, 1);
        QCOMPARE(status.progress, 47);
        QCOMPARE((QStringList{status.row.text, status.row.bytes, status.row.percent, status.row.left}),
                 (QStringList{row.text, row.bytes, row.percent, row.left}));
        QCOMPARE(status.row.text, QStringLiteral("Копіювання з «Відео» у «Архів»: 3 папки, 812 файлів"));
        QCOMPARE(status.row.percent, QStringLiteral("47%"));
        QCOMPARE(status.row.left, QStringLiteral("ще ~2 хв"));

        // Two: together.
        TransferTaskInfo queued = newTask(TransferKind::Move, QStringLiteral("C:/Telegram Desktop/x"), QStringLiteral("D:/Архів"));
        queued.id = 5;
        queued.state = TransferState::Queued;
        status = TransferTexts::status({running, queued}, 0);
        QCOMPARE(status.row.text, QStringLiteral("Копіювання з «Відео» у «Архів»: 3 папки, 812 файлів; ще 1 завдання чекає"));
        QCOMPARE(status.row.percent, QStringLiteral("47%"));
        QCOMPARE(status.active, 2);

        TransferTaskInfo done = finished(TransferKind::Copy, {{ResultGroup::Done, 30}, {ResultGroup::KeptExisting, 20}});
        done.id = 3;
        QCOMPARE(TransferTexts::status({done}, 0).state, State::Idle); // its result was seen
        status = TransferTexts::status({done}, 3);
        QVERIFY(!status.line.coloured); // no accent: nothing failed (task 033)
        TEXT_IS(status.line.text, QStringLiteral("Скопійовано з «Маки» у «Мальви» 30 файлів з 50: решту 20 ви пропустили"));
        QCOMPARE(status.state, State::Done);
        QVERIFY(status.details && !status.retry);
        QCOMPARE(status.task, 3);

        TransferTaskInfo failed = newTask(TransferKind::Copy, QStringLiteral("D:/Фото/Image"), QStringLiteral("D:/Фото/Image/x"));
        failed.id = 4;
        failed.state = TransferState::Failed;
        failed.problem = TransferProblem();
        failed.problem->kind = TransferProblem::Kind::IntoItself;
        failed.problem->path = QStringLiteral("D:/Image");
        status = TransferTexts::status({failed}, 4);
        QCOMPARE(status.state, State::Failed);
        TEXT_IS(status.line.text, QStringLiteral("Не вдалося скопіювати з «Фото» у «x»: папку «Image» не можна скопіювати в саму себе"));
        QVERIFY(status.line.coloured); // the whole sentence in the accent
        QVERIFY(TransferTexts::status({running, failed}, 4).columns); // the work before a result

        // A question first: its row, all of its text in the accent, the numbers not (task 033).
        status = TransferTexts::status({running, failed, photographer()}, 4);
        QCOMPARE(status.state, State::Waiting);
        QVERIFY(status.columns);
        TEXT_IS(status.row.text, QStringLiteral("Копіювання з «Маки» у «Мальви»: чекає на ваше рішення"));
        QCOMPARE(status.row.accent(), status.row.text.size());
        QCOMPARE(status.row.bytes, TransferTexts::size(0) + QStringLiteral(" з ") + TransferTexts::size(15 * kMB));
        QCOMPARE(status.task, 1);
        QCOMPARE(status.active, 1); // "Скасувати" is for the question's task only
        TEXT_IS(TransferTexts::status({oneFile()}, 0).row.text, QStringLiteral("Копіювання з «Завантаження» у «Documents»: чекає на ваше рішення"));
        use("en");
        TEXT_IS(TransferTexts::status({photographer()}, 0).row.text,
                QStringLiteral("Copying from “Маки” to “Мальви”: waiting for your decision"));
    }

    // ---------------------------------------------------------------- the panel (task 024)

    static TransferTaskInfo finishedAs(quint64 id, quint64 order)
    {
        TransferTaskInfo task = finished(TransferKind::Copy, {{ResultGroup::Done, 1}});
        task.id = id;
        task.finishedOrder = order;
        return task;
    }
    static TransferTaskInfo working(quint64 id)
    {
        TransferTaskInfo task = newTask(TransferKind::Copy, QStringLiteral("C:/a"), QStringLiteral("D:/b"));
        task.id = id;
        return task;
    }

    void panelOpensOnlyForAQuestion()
    {
        TransfersPanelState panel;
        panel.update({});
        QVERIFY(!panel.isOpen() && !panel.toggleShown());
        panel.update({working(2)});
        QVERIFY(!panel.isOpen() && !panel.toggleShown()); // one task: the status bar says it all
        panel.toggle();
        QVERIFY(!panel.isOpen());
        panel.update({working(2), working(3)});
        QVERIFY(!panel.isOpen() && panel.toggleShown());
        TransferTaskInfo failed = finishedAs(2, 1);
        failed.state = TransferState::Failed;
        panel.update({failed, working(3)});
        QVERIFY(!panel.isOpen() && panel.toggleShown());

        TransferTaskInfo question = photographer();
        panel.update({question});
        QVERIFY(panel.isOpen() && panel.toggleShown());
        QCOMPARE(panel.questionTask(), 1);
        panel.toggle(); // the user hid it: the same question does not open it again
        panel.update({question});
        QVERIFY(!panel.isOpen() && panel.toggleShown());
        panel.toggle();
        QVERIFY(panel.isOpen());
        question.question.reset(); // answered
        question.state = TransferState::Running;
        panel.update({question});
        QVERIFY(!panel.isOpen() && !panel.toggleShown());
        TransferTaskInfo again = photographer();
        again.id = 7;
        panel.update({question, again}); // another question
        QVERIFY(panel.isOpen());
    }

    // Opened by the user, it stays through a question, and goes with the second row.
    void panelOpenedByTheUser()
    {
        TransfersPanelState panel;
        panel.update({working(2), working(3)});
        panel.toggle();
        QVERIFY(panel.isOpen());
        panel.update({working(2), working(3), photographer()});
        QVERIFY(panel.isOpen());
        panel.update({working(2), working(3)});
        QVERIFY(panel.isOpen());
        panel.update({finishedAs(2, 1), finishedAs(3, 2)});
        QVERIFY(!panel.isOpen() && !panel.toggleShown());
    }

    static TransferTaskInfo failedAs(quint64 id, quint64 order)
    {
        TransferTaskInfo task = newTask(TransferKind::Copy, QStringLiteral("C:/AZ/a"), QStringLiteral("D:/b"));
        task.id = id;
        task.finishedOrder = order;
        task.state = TransferState::Failed;
        task.problem = TransferProblem();
        return task;
    }

    // 024-fix-1: what ended well leaves at once; its line stays in the status bar.
    void panelHoldsNoSuccess()
    {
        use("uk");
        TransfersPanelState panel;
        panel.update({working(1)});
        TransferTaskInfo skipped = finished(TransferKind::Copy, {{ResultGroup::KeptExisting, 2}});
        skipped.id = 1;
        skipped.finishedOrder = 1;
        TransferTaskInfo cancelled = finished(TransferKind::Copy, {{ResultGroup::Cancelled, 2}});
        cancelled.id = 2;
        cancelled.finishedOrder = 2;
        cancelled.state = TransferState::Cancelled;
        const TransferTaskInfo done = finishedAs(3, 3);
        for (const TransferTaskInfo &task : {skipped, cancelled, done}) {
            panel.update({task});
            QVERIFY(panel.rows().isEmpty() && !panel.toggleShown());
            const TransferTexts::Status status = TransferTexts::status({task}, task.id);
            QVERIFY(!status.line.text.isEmpty());
            QCOMPARE(status.state, TransferTexts::State::Done); // not in the colour of failures
            QVERIFY(!status.close);
            QVERIFY(!TransferTexts::row(task).coloured);
        }
    }

    // A failed task stays until the panel was open with it and a later task has finished.
    void panelKeepsFailuresUntilSeen()
    {
        TransfersPanelState panel;
        panel.update({failedAs(1, 1)});
        panel.setResultShown(1);
        QCOMPARE(panel.rows(), QList<quint64>{1});
        QVERIFY(!panel.toggleShown()); // the status bar says the same
        panel.setResultShown(0);
        panel.update({failedAs(1, 1), working(2)});
        QCOMPARE(panel.rows(), (QList<quint64>{2, 1}));
        panel.update({failedAs(1, 1), finishedAs(2, 2)});
        panel.setResultShown(2);
        panel.update({failedAs(1, 1), finishedAs(2, 2), finishedAs(3, 3)});
        QCOMPARE(panel.rows(), QList<quint64>{1});
        QVERIFY(panel.toggleShown() && !panel.isOpen()); // or it could never be seen
        panel.toggle();
        panel.update({failedAs(1, 1), finishedAs(2, 2), finishedAs(3, 3)});
        QCOMPARE(panel.rows(), QList<quint64>{1}); // it does not leave an open panel
        QVERIFY(panel.isOpen());
        panel.toggle();
        QVERIFY(panel.rows().isEmpty() && !panel.toggleShown());

        // Seen, but nothing has finished since: it waits for that.
        panel.update({failedAs(5, 5), working(6)});
        panel.toggle();
        panel.toggle();
        QCOMPARE(panel.rows(), (QList<quint64>{6, 5}));
        panel.update({failedAs(5, 5), finishedAs(6, 6)});
        QVERIFY(panel.rows().isEmpty());

        // Tried again and failed again: not seen.
        panel.update({working(5), working(7)});
        panel.update({failedAs(5, 7), finishedAs(7, 8)});
        QCOMPARE(panel.rows(), QList<quint64>{5});
    }

    // "Закрити" takes the task out of the queue.
    void panelClosedFailure()
    {
        TransfersPanelState panel;
        panel.update({failedAs(1, 1), failedAs(2, 2)});
        panel.toggle();
        QVERIFY(panel.isOpen());
        panel.update({failedAs(2, 2)});
        QCOMPARE(panel.rows(), QList<quint64>{2});
        panel.update({});
        QVERIFY(panel.rows().isEmpty() && !panel.isOpen() && !panel.toggleShown());
    }

    // A failure says what it is about, then why.
    void failedSaysWhat()
    {
        use("uk");
        TransferTaskInfo task = newTask(TransferKind::Copy, QStringLiteral("C:/AZ/a"), QStringLiteral("C:/03"));
        task.items << task.items.first();
        task.id = 1;
        task.fileCount = 0;
        task.folderCount = 2;
        task.state = TransferState::Failed;
        task.problem = TransferProblem();
        task.problem->kind = TransferProblem::Kind::NotEnoughSpace;
        task.problem->neededBytes = qint64(13.4 * 1024 * kMB);
        task.problem->availableBytes = qint64(10.3 * 1024 * kMB);
        const QString why = QStringLiteral("не вистачає місця на C: (потрібно %1, вільно %2)")
                                .arg(TransferTexts::size(task.problem->neededBytes),
                                     TransferTexts::size(task.problem->availableBytes));
        const TransferTexts::Row row = TransferTexts::row(task);
        TEXT_IS(row.text, QStringLiteral("Не вдалося скопіювати з «AZ» у «03»: ") + why);
        QVERIFY(row.coloured);
        const TransferTexts::Status status = TransferTexts::status({task}, 1);
        TEXT_IS(status.line.text, row.text);
        QVERIFY(status.line.coloured);
        QCOMPARE(status.state, TransferTexts::State::Failed);
        QVERIFY(status.retry && status.close);
        task.problem->kind = TransferProblem::Kind::TargetMissing;
        task.problem->path = QStringLiteral("C:/03");
        QVERIFY(TransferTexts::row(task).text.startsWith(QStringLiteral("Не вдалося скопіювати з «AZ» у «03»: ")));
        task.targetFolder = QStringLiteral("/home/03"); // no drive letters
        task.problem->kind = TransferProblem::Kind::NotEnoughSpace;
        QVERIFY(TransferTexts::row(task).text.contains(QStringLiteral("не вистачає місця (")));
    }

    // One of nine folders holds the target (024-fix-2): how many of those chosen, and why.
    void oneOfNineIntoItself()
    {
        use("uk");
        TransferTaskInfo task = finished(TransferKind::Copy, {{ResultGroup::Done, 396}});
        task.id = 1;
        task.items.fill(task.items.first(), 9);
        task.groups[size_t(ResultGroup::IntoItself)].folders = 1;
        task.groups[size_t(ResultGroup::IntoItself)].paths << QStringLiteral("C:/Фото/Маки/3-Заміна і Кошик");
        task.totalObjects += 1;
        const QString why = QStringLiteral("папку «3-Заміна і Кошик» не можна скопіювати в саму себе");
        const TransferTexts::Status status = TransferTexts::status({task}, 1);
        // Not by the user's will: "Не скопійовано", though 8 were (task 033).
        // "1 of 9": of what was chosen; a folder among them, so "objects".
        TEXT_IS(status.line.text, QStringLiteral("Не скопійовано з «Маки» у «Мальви» 1 об'єкт з 9: ") + why);
        QVERIFY(status.line.coloured);
        QVERIFY(status.close && !status.retry && status.details);
        TEXT_IS(TransferTexts::row(task).text, status.line.text);
        task.kind = TransferKind::Move;
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Не переміщено з «Маки» у «Мальви» 1 об'єкт з 9: "
                                                             "папку «3-Заміна і Кошик» не можна перемістити в саму себе"));
        use("en");
        task.kind = TransferKind::Copy;
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Could not copy 1 of 9 items from “Маки” to “Мальви”: "
                                                             "the folder “3-Заміна і Кошик” cannot be copied into itself"));
        use("uk");
        // With another reason the objects are counted.
        task.kind = TransferKind::Copy;
        task.groups[size_t(ResultGroup::KeptExisting)].files = 3;
        task.totalObjects += 3;
        TEXT_IS(TransferTexts::result(task),
                 QStringLiteral("Не скопійовано з «Маки» у «Мальви» 4 об'єкти з 400, з двох різних причин"));
    }

    // ---------------------------------------------------------------- no room (text_fit.h)

    void shortNames()
    {
        const auto measure = [](const QString &text, qsizetype) { return static_cast<int>(text.size()); };
        const QString from = QStringLiteral("«Нові знімки з відпустки в 2026»");
        const QString to = QStringLiteral("«Архів родинних фотографій 2026»");
        QCOMPARE(shortenedMiddle(QStringLiteral("«DUO-test»"), 0), QStringLiteral("«DUO-test»"));
        QCOMPARE(shortenedMiddle(from, 0), QStringLiteral("«Нові зні…в 2026»"));
        QCOMPARE(shortenedMiddle(from, 100), from);

        TextToFit line;
        line.text = QStringLiteral("з «AZ» у «DUO-test»");
        line.places = line.text.size();
        line.text += QStringLiteral(" · 115 папок, 384 файли");
        line.names = QStringList{QStringLiteral("«AZ»"), QStringLiteral("«DUO-test»")};
        QCOMPARE(fitText(line, 100, measure).text, line.text);
        QCOMPARE(fitText(line, 30, measure).text, QStringLiteral("з «AZ» у «DUO-test» · 115 папо…").left(29) + QChar(0x2026));
        QCOMPARE(fitText(line, 20, measure).text, QStringLiteral("з «AZ» у «DUO-test»…"));

        line.text = QStringLiteral("з %1 у %2").arg(from, to);
        line.places = line.text.size();
        line.text += QStringLiteral(" · 1 папка");
        line.names = QStringList{from, to};
        // The counts go first, the names are whole as long as they fit.
        QVERIFY(fitText(line, static_cast<int>(line.places) + 1, measure).text.startsWith(line.text.left(line.places)));
        for (int width = 40; width <= line.places; ++width) {
            const QString text = fitText(line, width, measure).text;
            QVERIFY2(text.size() <= width, qPrintable(text));
            QVERIFY2(text.startsWith(QStringLiteral("з «Нові зні")) && text.contains(QStringLiteral("в 2026» у «Архів ро"))
                         && text.contains(QStringLiteral("й 2026»")),
                     qPrintable(text));
        }

        // A failed row: the counts go, then the end of the reason; never the places.
        TextToFit failed;
        failed.text = QStringLiteral("з «AZ» у «03» · 2 папки · немає місця");
        failed.places = 13;
        failed.tail = 14;
        QCOMPARE(fitText(failed, 30, measure).text, QStringLiteral("з «AZ» у «03»… · немає місця"));
        QCOMPARE(fitText(failed, 25, measure).text, QStringLiteral("з «AZ» у «03» · немає мі…"));

        // A reason at the end stays whole; the strong part follows its name.
        TextToFit result;
        result.text = QStringLiteral("Не скопійовано 2 папки з %1 у «03»: немає місця").arg(from);
        result.head = result.text.indexOf(QLatin1Char(':')) + 1;
        result.names = QStringList{from, QStringLiteral("«03»")};
        const FittedText fitted = fitText(result, static_cast<int>(result.text.size()) - 10, measure);
        QVERIFY(fitted.text.endsWith(QStringLiteral("у «03»: немає місця")));
        QCOMPARE(fitted.text.left(fitted.head).back(), QLatin1Char(':'));
    }

    // A name that looks like a placeholder stays as it is.
    void namesWithPercentSigns()
    {
        use("uk");
        TransferTaskInfo task = photographer();
        task.items.first().source = QStringLiteral("C:/%2/x");
        task.targetFolder = QStringLiteral("C:/%1");
        TEXT_IS(TransferTexts::row(task).text, QStringLiteral("Копіювання з «%2» у «%1»: чекає на ваше рішення"));
        task.state = TransferState::Running;
        task.question.reset();
        TEXT_IS(TransferTexts::row(task).text, QStringLiteral("Копіювання з «%2» у «%1»: 1 папка, 50 файлів"));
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
        TEXT_IS(row.text, QStringLiteral("Видалення з «Маки» в Кошик: 1 папка, 120 файлів"));
        QCOMPARE(row.percent, QStringLiteral("49%"));
        QCOMPARE(TransferTexts::status({task}, 0).row.text, row.text);
        task.forGood = true;
        TEXT_IS(TransferTexts::row(task).text, QStringLiteral("Видалення назавжди з «Маки»: 1 папка, 120 файлів"));
        use("en");
        TEXT_IS(TransferTexts::row(deleting(120, 1)).text,
                 QStringLiteral("Moving to the Trash from “Маки”: 1 folder, 120 files"));
        TEXT_IS(TransferTexts::row(task).text, QStringLiteral("Deleting for good from “Маки”: 1 folder, 120 files"));
    }

    void deleteResults()
    {
        use("uk");
        TransferTaskInfo task = deleting(3, 1);
        task.state = TransferState::Done;
        task.items << task.items.first();
        task.groups[size_t(ResultGroup::Done)].files = 3;
        task.groups[size_t(ResultGroup::Done)].folders = 1;
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Переміщено в Кошик з «Маки»: 1 папка, 3 файли"));
        QVERIFY(!TransferTexts::hasDetails(task));
        TEXT_IS(TransferTexts::row(task).text, TransferTexts::result(task));
        TransferTaskInfo one = deleting(1, 0);
        one.state = TransferState::Done;
        one.items.first().source = QStringLiteral("C:/Фото/Маки/ПРОЧИТАЙ МЕНЕ.txt");
        one.groups[size_t(ResultGroup::Done)].files = 1;
        TEXT_IS(TransferTexts::result(one), QStringLiteral("Переміщено в Кошик «ПРОЧИТАЙ МЕНЕ.txt» з «Маки»"));
        task.forGood = true;
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Видалено назавжди з «Маки»: 1 папка, 3 файли"));
        use("en");
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Deleted for good from “Маки”: 1 folder, 3 files"));
        task.groups[size_t(ResultGroup::Done)].files = 0;
        task.totalObjects = 1;
        task.forGood = false;
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Moved to the Trash from “Маки”: 1 folder"));
    }

    // Task 028: some did not fit in the Trash.
    void tooLargeForTrash()
    {
        use("uk");
        TransferTaskInfo task = deleting(12, 0);
        task.items << task.items.first();
        task.state = TransferState::DecisionNeeded;
        task.trashQuestion = TrashQuestion{{QStringLiteral("C:/Фото/Маки/a"), QStringLiteral("C:/Фото/Маки/b")}, 2, 0};
        const TransferTexts::Row row = TransferTexts::row(task);
        TEXT_IS(row.text, QStringLiteral("Видалення з «Маки» в Кошик: чекає на ваше рішення"));
        QVERIFY(row.coloured);
        QCOMPARE(row.state, TransferTexts::State::Waiting);

        DeleteRequest request;
        request.tooLarge = request.forGood = true;
        request.paths = {QStringLiteral("C:/a"), QStringLiteral("C:/b")};
        const auto question = [&request](qint64 files, qint64 folders) {
            request.files = files;
            request.folders = folders;
            return FileActionTexts::deleteQuestion(request);
        };
        QCOMPARE(question(5, 0), QStringLiteral("5 файлів не вміщаються в Кошик і буде <b>видалено назавжди</b>."));
        request.hasRest = true;
        QCOMPARE(question(2, 1), QStringLiteral("1 папка, 2 файли не вміщаються в Кошик і буде <b>видалено назавжди</b>. "
                                                "Решта потрапить у Кошик."));
        request.tooLong = true;
        request.hasRest = false;
        QCOMPARE(question(5, 0), QStringLiteral("5 файлів не вміщаються в Кошик або мають задовгий для нього шлях і буде "
                                                "<b>видалено назавжди</b>."));
        request.tooLarge = false;
        QCOMPARE(question(5, 0),
                 QStringLiteral("5 файлів мають задовгий шлях для Кошика і буде <b>видалено назавжди</b>."));
        request.paths = {QStringLiteral("C:/звіт.txt")};
        QCOMPARE(question(1, 0),
                 QStringLiteral("Файл «звіт.txt» має задовгий шлях для Кошика і буде <b>видалено назавжди</b>."));
        request.tooLong = false;
        request.tooLarge = true;
        request.paths = {QStringLiteral("C:/фільм.mkv")};
        request.hasRest = false;
        QCOMPARE(question(1, 0),
                 QStringLiteral("Файл «фільм.mkv» не вміщається в Кошик і буде <b>видалено назавжди</b>."));

        task.trashQuestion.reset();
        task.state = TransferState::Done;
        task.totalObjects = 12;
        task.groups[size_t(ResultGroup::Done)].files = 10;
        task.groups[size_t(ResultGroup::DeletedForGood)].files = 2;
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Переміщено в Кошик з «Маки»: 10 файлів; "
                                                             "2 видалено назавжди, бо не вмістилися в Кошик"));
        TEXT_IS(TransferTexts::row(task).text, TransferTexts::result(task));
        use("en");
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Moved to the Trash from “Маки”: 10 files; "
                                                             "2 deleted for good because they did not fit in the Trash"));
        use("uk");
        QCOMPARE(TransferTexts::groupTitle(task, ResultGroup::DeletedForGood), QStringLiteral("Видалено назавжди"));
        task.groups[size_t(ResultGroup::Done)].files = 0;
        task.totalObjects = 2;
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Видалено назавжди з «Маки»: 2 файли"));
        TEXT_IS(TransferTexts::row(task).text, TransferTexts::result(task));
    }

    void newReasons()
    {
        use("uk");
        TransferFailure failure;
        failure.kind = TransferErrorKind::NameNotAllowed;
        QCOMPARE(TransferTexts::shortReason(failure), QStringLiteral("назва недопустима на цьому диску"));
        QCOMPARE(TransferTexts::error(failure.kind), QStringLiteral("Назва недопустима на цьому диску"));
        failure.kind = TransferErrorKind::TooLargeForTrash;
        QCOMPARE(TransferTexts::shortReason(failure), QStringLiteral("не вміщається в Кошик"));
        failure.kind = TransferErrorKind::PathTooLongForTrash;
        QCOMPARE(TransferTexts::shortReason(failure), QStringLiteral("шлях задовгий для Кошика"));
        failure.kind = TransferErrorKind::CannotWrite;
        failure.leftOver = QStringLiteral("E:/Фото/1.jpg.duo-0123abcd.tmp");
        QCOMPARE(TransferTexts::shortReason(failure),
                 QStringLiteral("не вдалося записати, там лишився недописаний файл «1.jpg.duo-0123abcd.tmp»"));
    }

    void deleteFailures()
    {
        use("uk");
        TransferTaskInfo task = deleting(1, 0);
        task.state = TransferState::Done;
        task.items.first().source = QStringLiteral("C:/Фото/Маки/звіт.pdf");
        task.groups[size_t(ResultGroup::Failed)].files = 1;
        task.failures << stuck(QStringLiteral("C:/Фото/Маки/звіт.pdf"), platform::SystemErrorCause::InUse);
        const TransferTexts::Status status = TransferTexts::status({task}, task.id);
        // The name once: the reason does not say it again (task 033).
        TEXT_IS(status.line.text, QStringLiteral("Не вдалося видалити «звіт.pdf»: він відкритий в іншій програмі"));
        QVERIFY(status.line.coloured);
        QVERIFY(status.retry && !status.details);
        TEXT_IS(TransferTexts::row(task).text, status.line.text);
        use("en");
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Could not delete “звіт.pdf”: it is open in another program"));
        use("uk");
        // The file in the way inside a folder is the one named.
        task.items.first().source = QStringLiteral("C:/Фото/Маки/Робота");
        task.failures.first().item.source = QStringLiteral("C:/Фото/Маки/Робота");
        task.failures.first().stuck = QStringLiteral("C:/Фото/Маки/Робота/договір.docx");
        TEXT_IS(TransferTexts::result(task),
                 QStringLiteral("Не вдалося видалити «Робота»: «договір.docx» відкритий в іншій програмі"));
        // Some went, some did not: still "Не видалено", with how many.
        task.items << task.items.first();
        task.groups[size_t(ResultGroup::Done)].files = 4;
        task.totalObjects = 5;
        TEXT_IS(TransferTexts::result(task),
                 QStringLiteral("Не видалено з «Маки» 1 файл з 5: «договір.docx» відкритий в іншій програмі"));
        task.failures << stuck(QStringLiteral("C:/Фото/Маки/b"), platform::SystemErrorCause::NoAccess);
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Не видалено з «Маки» 1 файл з 5, з двох різних причин"));
        use("en");
        TEXT_IS(TransferTexts::result(task), QStringLiteral("Could not delete 1 of 5 files from “Маки”, for two different reasons"));
        use("uk");
        QVERIFY(TransferTexts::hasDetails(task));
        for (const TransferErrorKind kind :
             {TransferErrorKind::CannotTrash, TransferErrorKind::CannotDelete, TransferErrorKind::NoTrash}) {
            QVERIFY(!TransferTexts::error(kind).isEmpty());
            QVERIFY(!TransferTexts::shortReason(stuck(QString(), platform::SystemErrorCause::Other, kind)).isEmpty());
        }
        QCOMPARE(TransferTexts::groupTitle(task, ResultGroup::Done), QStringLiteral("Видалено в Кошик"));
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
        QCOMPARE(FileActionTexts::newItemName(FileAction::NewFolder), QStringLiteral("Нова папка"));
        // The clipboard (task 026).
        using duo::core::CopyAs;
        const QString path = QStringLiteral("C:\\Фото\\1.jpg");
        QCOMPARE(FileActionTexts::copiedAs(CopyAs::FullPath, 1, path), QStringLiteral("Скопійовано шлях «C:\\Фото\\1.jpg»"));
        QCOMPARE(FileActionTexts::copiedAs(CopyAs::QuotedPath, 3, path), QStringLiteral("Скопійовано 3 шляхи"));
        QCOMPARE(FileActionTexts::copiedAs(CopyAs::Name, 1, QStringLiteral("1.jpg")),
                 QStringLiteral("Скопійовано ім'я «1.jpg»"));
        QCOMPARE(FileActionTexts::copiedAs(CopyAs::Name, 3, path), QStringLiteral("Скопійовано 3 імені"));
        QCOMPARE(FileActionTexts::clipboardRefused(),
                 QStringLiteral("Не вдалося скопіювати: буфер обміну зайнятий іншою програмою, спробуйте ще раз"));
        QCOMPARE(FileActionTexts::noFilesToPaste(), QStringLiteral("У буфері обміну немає файлів"));
        QCOMPARE(TransferTexts::nothingMoved(FileActionTexts::alreadyInFolder()),
                 QStringLiteral("Нічого не переміщено: файли вже в цій папці"));
        QCOMPARE(FileActionTexts::renamed(QStringLiteral("a%2"), QStringLiteral("b")),
                 QStringLiteral("Перейменовано «a%2» на «b»")); // never an arrow (task 033)
        FileActionResult refused;
        refused.cause = platform::SystemErrorCause::NoAccess;
        const QString windows = QStringLiteral("C:/Windows");
        QCOMPARE(FileActionTexts::notCreated(FileActionTexts::createReason(windows, refused), true),
                 QStringLiteral("Не вдалося створити папку: немає доступу до «Windows»"));
        QCOMPARE(FileActionTexts::notCreated(FileActionTexts::createReason(windows, refused), false),
                 QStringLiteral("Не вдалося створити файл: немає доступу до «Windows»"));
        refused.folderMissing = true;
        QCOMPARE(FileActionTexts::createReason(windows, refused), QStringLiteral("папки «Windows» вже немає"));
        using Status = PaneList::Status;
        for (const Status status : {Status::NoFolder, Status::Reading, Status::Unavailable, Status::Stopped})
            QVERIFY(!FileActionTexts::noFolderReason(status).isEmpty());
        refused.cause = platform::SystemErrorCause::InUse;
        QCOMPARE(FileActionTexts::notRenamed(QStringLiteral("a"), FileActionTexts::renameReason(QStringLiteral("a"), refused)),
                 QStringLiteral("Не вдалося перейменувати «a»: він відкритий в іншій програмі"));
        refused.cause = platform::SystemErrorCause::Other;
        refused.check.problem = NameProblem::Taken;
        QCOMPARE(FileActionTexts::notRenamed(QStringLiteral("a"), FileActionTexts::renameReason(QStringLiteral("a"), refused)),
                 QStringLiteral("Не вдалося перейменувати «a»: така назва вже є в цій папці"));
        use("en");
        QCOMPARE(FileActionTexts::notRenamed(QStringLiteral("a"), FileActionTexts::renameReason(QStringLiteral("a"), refused)),
                 QStringLiteral("Could not rename “a”: that name is already used in this folder"));
        QCOMPARE(FileActionTexts::copiedAs(CopyAs::Name, 3, path), QStringLiteral("Copied 3 names"));
        QCOMPARE(FileActionTexts::copiedAs(CopyAs::FullPath, 3, path), QStringLiteral("Copied 3 paths"));
    }

    // --- New file and open (task 027)

    // The question before DUO closes while tasks work or wait (task 034).
    void stillRunning()
    {
        constexpr qint64 kGB = 1024LL * 1024 * 1024;
        TransferTaskInfo copy = newTask(TransferKind::Copy, QStringLiteral("C:/Відео/x"), QStringLiteral("D:/Архів"));
        copy.doneBytes = 3 * kGB;
        copy.totalBytes = 12 * kGB;
        TransferTaskInfo waiting = newTask(TransferKind::Move, QStringLiteral("C:/Фото/y"), QStringLiteral("D:/Архів"));
        waiting.state = TransferState::Queued;
        TransferTaskInfo done = copy;
        done.state = TransferState::Done;
        use("en");
        QCOMPARE(TransferTexts::stillRunning({copy, done}),
                 QStringLiteral("Copying is still running: %1 of %2").arg(TransferTexts::size(3 * kGB), TransferTexts::size(12 * kGB)));
        QCOMPARE(TransferTexts::stillRunning({waiting}), QStringLiteral("Moving is still running"));
        QCOMPARE(TransferTexts::stillRunning({copy, waiting}),
                 QStringLiteral("2 tasks are still running: %1 of %2").arg(TransferTexts::size(3 * kGB), TransferTexts::size(12 * kGB)));
        QCOMPARE(TransferTexts::stillRunning({done}), QString());
        QCOMPARE(TransferTexts::stopAndClose(), QStringLiteral("Stop and close"));
        QCOMPARE(TransferTexts::doNotClose(), QStringLiteral("Don't close"));
        use("uk");
        QCOMPARE(TransferTexts::stillRunning({copy}),
                 QStringLiteral("Копіювання ще триває: %1 з %2").arg(TransferTexts::size(3 * kGB), TransferTexts::size(12 * kGB)));
        QCOMPARE(TransferTexts::stillRunning({copy, waiting}).section(QLatin1Char(':'), 0, 0),
                 QStringLiteral("Ще тривають 2 завдання"));
        TransferTaskInfo third = waiting;
        QList<TransferTaskInfo> five{copy, waiting, third, third, third};
        QCOMPARE(TransferTexts::stillRunning(five).section(QLatin1Char(':'), 0, 0), QStringLiteral("Ще тривають 5 завдань"));
        QCOMPARE(TransferTexts::stopAndClose(), QStringLiteral("Зупинити й закрити"));
        QCOMPARE(TransferTexts::doNotClose(), QStringLiteral("Не закривати"));
    }

    void newFile()
    {
        use("uk");
        QCOMPARE(FileActionTexts::newItemName(FileAction::NewFile), QStringLiteral("Новий файл.txt"));
        QCOMPARE(FileActionTexts::created(QStringLiteral("a%1.txt"), false), QStringLiteral("Створено файл «a%1.txt»"));
        // Task 034.
        QCOMPARE(FileActionTexts::createdHidden(QStringLiteral(".gitignore")),
                 QStringLiteral("Створено файл «.gitignore»: він прихований"));
        QCOMPARE(FileActionTexts::alreadyExists(QStringLiteral("report.md")),
                 QStringLiteral("«report.md» уже є в цій папці"));
        QCOMPARE(FileActionTexts::notCreated(QStringLiteral("немає доступу до «Фото»"), false),
                 QStringLiteral("Не вдалося створити файл: немає доступу до «Фото»"));
        use("en");
        QCOMPARE(FileActionTexts::newItemName(FileAction::NewFile), QStringLiteral("New file.txt"));
        QCOMPARE(FileActionTexts::createdHidden(QStringLiteral(".gitignore")),
                 QStringLiteral("Created the file “.gitignore”: it is hidden"));
        QCOMPARE(FileActionTexts::alreadyExists(QStringLiteral("report.md")),
                 QStringLiteral("“report.md” already exists in this folder"));
        use("uk");
        QCOMPARE(TransferTexts::stepName(stepOf(ActionKind::NewFile, 1, QStringLiteral("a.txt"))),
                 QStringLiteral("створити файл «a.txt»"));
    }

    void notOpened()
    {
        use("uk");
        using platform::OpenStatus;
        const auto one = [](const QString &name, const platform::OpenResult &result) {
            OpenReport report;
            report.files = 1;
            report.failures << OpenReport::Failure{QStringLiteral("C:/Фото/") + name, result};
            return FileActionTexts::notOpened(report);
        };
        QCOMPARE(one(QStringLiteral("звіт.xyz"), {OpenStatus::NoProgram}),
                 QStringLiteral("Не вдалося відкрити «звіт.xyz»: немає програми для файлів .xyz"));
        QCOMPARE(one(QStringLiteral("звіт"), {OpenStatus::NoProgram}),
                 QStringLiteral("Не вдалося відкрити «звіт»: немає програми для файлів без розширення"));
        QCOMPARE(one(QStringLiteral("x%2"), {OpenStatus::Missing}), QStringLiteral("Не вдалося відкрити «x%2»: файла вже немає"));
        QCOMPARE(one(QStringLiteral("x"), {OpenStatus::NoAccess}), QStringLiteral("Не вдалося відкрити «x»: немає доступу до файла"));
        QCOMPARE(one(QStringLiteral("x"), {OpenStatus::Cancelled}), QStringLiteral("Не вдалося відкрити «x»: ви скасували"));
        QCOMPARE(one(QStringLiteral("x"), {OpenStatus::Failed, QStringLiteral("Two\nlines.")}),
                 QStringLiteral("Не вдалося відкрити «x»: Two lines."));
        QCOMPARE(one(QStringLiteral("x"), {OpenStatus::Failed}),
                 QStringLiteral("Не вдалося відкрити «x»: система не пояснила чому"));

        OpenReport report;
        report.files = 3;
        report.opened = 3;
        QCOMPARE(FileActionTexts::notOpened(report), QString());
        report.files = 25;
        report.opened = 10;
        QCOMPARE(FileActionTexts::notOpened(report), QStringLiteral("Відкрито 10 файлів з 25: більше 10 за раз DUO не відкриває"));
        report.files = 3;
        report.opened = 2;
        report.failures << OpenReport::Failure{QStringLiteral("C:/a.xyz"), {OpenStatus::NoProgram}};
        QCOMPARE(FileActionTexts::notOpened(report),
                 QStringLiteral("Відкрито 2 файли з 3: немає програми для файлів .xyz («a.xyz»)"));
        report.files = 2;
        report.opened = 0;
        report.folders = 1;
        report.failures.clear();
        QCOMPARE(FileActionTexts::notOpened(report), QStringLiteral("Відкрито 0 файлів з 3: папки відкриваються по одній"));
        report.opened = 1;
        report.failures << OpenReport::Failure{QStringLiteral("C:/a.xyz"), {OpenStatus::NoProgram}}
                        << OpenReport::Failure{QStringLiteral("C:/b.txt"), {OpenStatus::Missing}};
        report.files = 3;
        QCOMPARE(FileActionTexts::notOpened(report), QStringLiteral("Відкрито 1 файл з 4, з трьох різних причин"));
        use("en");
        report.failures.clear();
        report.folders = 0;
        report.files = 25;
        report.opened = 10;
        QCOMPARE(FileActionTexts::notOpened(report), QStringLiteral("Opened 10 of 25 files: DUO opens at most 10 at once"));
        report.files = 2;
        report.folders = 1;
        report.opened = 2;
        QCOMPARE(FileActionTexts::notOpened(report), QStringLiteral("Opened 2 of 3 files: folders open one at a time"));
    }

    // "Подробиці" of the line (task 035): each reason once, in the order of the line, with its files.
    void notOpenedGroups()
    {
        use("en");
        using platform::OpenStatus;
        OpenReport report;
        report.files = 14;
        report.folders = 2;
        report.opened = 7;
        report.failures << OpenReport::Failure{QStringLiteral("C:/a.xyz"), {OpenStatus::NoProgram}}
                        << OpenReport::Failure{QStringLiteral("C:/b.txt"), {OpenStatus::Missing}}
                        << OpenReport::Failure{QStringLiteral("C:/c.xyz"), {OpenStatus::NoProgram}};
        const QList<FileActionTexts::NotOpenedGroup> groups = FileActionTexts::notOpenedGroups(report);
        QCOMPARE(groups.size(), 4);
        QCOMPARE(groups[0].reason, QStringLiteral("no program opens .xyz files"));
        QCOMPARE(groups[0].paths, (QStringList{QStringLiteral("C:/a.xyz"), QStringLiteral("C:/c.xyz")}));
        QCOMPARE(groups[0].count, 2);
        QCOMPARE(groups[1].reason, QStringLiteral("the file is no longer there"));
        QCOMPARE(groups[1].count, 1);
        QCOMPARE(groups[2].reason, QStringLiteral("DUO opens at most 10 at once"));
        QVERIFY(groups[2].paths.isEmpty());
        QCOMPARE(groups[2].count, 4);
        QCOMPARE(groups[3].reason, QStringLiteral("folders open one at a time"));
        QCOMPARE(groups[3].count, 2);
        QCOMPARE(FileActionTexts::notOpened(report), QStringLiteral("Opened 7 of 16 files, for 4 different reasons"));

        report = {};
        report.files = 1;
        report.failures << OpenReport::Failure{QStringLiteral("C:/a.xyz"), {OpenStatus::NoProgram}};
        QCOMPARE(FileActionTexts::notOpenedGroups(report).size(), 1);
    }

    // --- Undo and redo (task 025)

    static ActionStep stepOf(ActionKind kind, qint64 files, const QString &name = {}, const QString &newName = {})
    {
        ActionStep step;
        step.kind = kind;
        step.name = name;
        step.newName = newName;
        step.sourceFolder = QStringLiteral("C:/Фото");
        step.targetFolder = QStringLiteral("D:/Архів");
        DoneObject object;
        object.files = files;
        step.objects << object;
        return step;
    }
    static TransferTaskInfo undone(const ActionStep &step, qint64 done, bool redo = false)
    {
        TransferTaskInfo task;
        task.id = 1;
        task.finishedOrder = 1;
        task.kind = redo ? TransferKind::Redo : TransferKind::Undo;
        task.state = TransferState::Done;
        task.counting = false;
        task.step = step;
        task.targetFolder = step.sourceFolder;
        task.fileCount = step.files();
        task.totalObjects = step.files();
        task.groups[size_t(ResultGroup::Done)].files = done;
        task.groups[size_t(ResultGroup::Failed)].files = step.files() - done;
        return task;
    }
    static TransferFailure failed(const QString &path, TransferErrorKind kind)
    {
        TransferFailure failure;
        failure.item.source = path;
        failure.kind = kind;
        return failure;
    }

    void stepNames()
    {
        use("uk");
        const ActionStep move = stepOf(ActionKind::Move, 12);
        QCOMPARE(TransferTexts::stepCommand(&move, false), QStringLiteral("Скасувати: перемістити 12 файлів"));
        QCOMPARE(TransferTexts::stepCommand(&move, true), QStringLiteral("Повторити: перемістити 12 файлів"));
        QCOMPARE(TransferTexts::stepCommand(nullptr, false), QStringLiteral("Скасувати"));
        QCOMPARE(TransferTexts::stepCommand(nullptr, true), QStringLiteral("Повторити"));
        QCOMPARE(TransferTexts::nothingToDo(false), QStringLiteral("Нічого скасовувати"));
        QCOMPARE(TransferTexts::undoLink(), QStringLiteral("Скасувати"));
        QCOMPARE(TransferTexts::redoLink(), QStringLiteral("Повторити дію"));
        QCOMPARE(TransferTexts::stepBusy(false), QStringLiteral("Зачекайте: попереднє скасування ще триває"));
        QCOMPARE(TransferTexts::stepName(stepOf(ActionKind::Copy, 1, QStringLiteral("звіт.pdf"))),
                 QStringLiteral("скопіювати «звіт.pdf»"));
        QCOMPARE(TransferTexts::stepName(stepOf(ActionKind::Delete, 3)), QStringLiteral("видалити 3 файли"));
        QCOMPARE(TransferTexts::stepName(stepOf(ActionKind::Rename, 1, QStringLiteral("a%2"), QStringLiteral("b"))),
                 QStringLiteral("перейменувати «a%2» на «b»"));
        QCOMPARE(TransferTexts::stepName(stepOf(ActionKind::NewFolder, 1, QStringLiteral("X"))),
                 QStringLiteral("створити папку «X»"));
        ActionStep mixed = stepOf(ActionKind::Move, 3);
        mixed.objects.first().folders = 1;
        QCOMPARE(TransferTexts::stepName(mixed), QStringLiteral("перемістити 3 файли і 1 папку"));
        use("en");
        QCOMPARE(TransferTexts::stepCommand(&move, false), QStringLiteral("Undo: move 12 files"));
    }

    void stepResults()
    {
        use("uk");
        const ActionStep move = stepOf(ActionKind::Move, 12);
        TEXT_IS(TransferTexts::result(undone(move, 12)), QStringLiteral("Скасовано переміщення 12 файлів: їх повернуто в «Фото»"));
        TEXT_IS(TransferTexts::result(undone(move, 12, true)), QStringLiteral("Повторено переміщення 12 файлів"));
        const ActionStep copy = stepOf(ActionKind::Copy, 12);
        TEXT_IS(TransferTexts::result(undone(copy, 12)), QStringLiteral("Скасовано копіювання 12 файлів: копії переміщено в Кошик"));
        TEXT_IS(TransferTexts::result(undone(copy, 12, true)), QStringLiteral("Повторено копіювання 12 файлів"));
        TEXT_IS(TransferTexts::result(undone(stepOf(ActionKind::Delete, 3), 3)),
                 QStringLiteral("Скасовано видалення 3 файлів: їх відновлено в «Фото»"));
        TEXT_IS(TransferTexts::result(undone(stepOf(ActionKind::NewFolder, 1, QStringLiteral("Рахунки")), 1)),
                 QStringLiteral("Скасовано створення папки «Рахунки»"));
        TEXT_IS(TransferTexts::result(undone(stepOf(ActionKind::Rename, 1, QStringLiteral("a"), QStringLiteral("b")), 1)),
                 QStringLiteral("Скасовано перейменування з «a» на «b»"));
        TransferTaskInfo running = undone(copy, 0);
        running.state = TransferState::Running;
        running.groups = {};
        TEXT_IS(TransferTexts::row(running).text, QStringLiteral("Скасування копіювання 12 файлів"));
        TransferTaskInfo task = undone(move, 11);
        task.failures << failed(QStringLiteral("D:/Архів/звіт.pdf"), TransferErrorKind::ChangedSince);
        QVERIFY(TransferTexts::resultLine(task).coloured);
        QVERIFY(!task.canRetry());
        TransferTaskInfo folder = undone(stepOf(ActionKind::NewFolder, 1, QStringLiteral("Рахунки")), 0);
        folder.failures << failed(QStringLiteral("D:/Архів/Рахунки"), TransferErrorKind::FolderNotEmpty);
        TEXT_IS(TransferTexts::result(folder), QStringLiteral("Не вдалося скасувати створення папки «Рахунки»: у ній уже є файли"));
        TransferTaskInfo cancelled = undone(move, 5);
        cancelled.state = TransferState::Cancelled;
        cancelled.groups[size_t(ResultGroup::Failed)].files = 0;
        cancelled.groups[size_t(ResultGroup::Cancelled)].files = 7;
        TEXT_IS(TransferTexts::result(cancelled),
                 QStringLiteral("Перервано скасування переміщення 12 файлів: встигло скасуватися 5 з 12"));
        QVERIFY(!TransferTexts::resultLine(cancelled).coloured); // the user's own cancel has no colour
        use("en");
        TEXT_IS(TransferTexts::result(undone(copy, 12)), QStringLiteral("Undid copying 12 files: the copies were moved to the Trash"));
        TEXT_IS(TransferTexts::result(undone(move, 12)), QStringLiteral("Undid moving 12 files: they are back in “Фото”"));
        TEXT_IS(TransferTexts::result(undone(stepOf(ActionKind::Delete, 3), 3)),
                 QStringLiteral("Undid deleting 3 files: they were restored to “Фото”"));
        TEXT_IS(TransferTexts::result(undone(copy, 12, true)), QStringLiteral("Redid copying 12 files"));
        TEXT_IS(TransferTexts::result(undone(stepOf(ActionKind::NewFolder, 1, QStringLiteral("Invoices")), 1)),
                 QStringLiteral("Undid creating the folder “Invoices”"));
        TEXT_IS(TransferTexts::result(undone(stepOf(ActionKind::Rename, 1, QStringLiteral("a"), QStringLiteral("b")), 1)),
                 QStringLiteral("Undid renaming “a” to “b”"));
        TEXT_IS(TransferTexts::result(folder), QStringLiteral("Could not undo creating the folder “Рахунки”: it already has files in it"));
        TEXT_IS(TransferTexts::row(running).text, QStringLiteral("Undoing the copy of 12 files"));
        QCOMPARE(TransferTexts::stepBusy(false), QStringLiteral("Please wait: the previous undo is still running"));
        use("uk");
        // Every reason has words, with the name and without it.
        using enum TransferErrorKind;
        for (const TransferErrorKind kind : {ChangedSince, PlaceTaken, PlaceMissing, DiskGone, NotInTrash,
                                             FolderNotEmpty, ReplacedForGood, ReplacedNotInTrash, CannotMoveBack,
                                             CannotRestore}) {
            const TransferFailure failure = failed(QStringLiteral("D:/Архів/звіт.pdf"), kind);
            QVERIFY(!TransferTexts::error(kind).isEmpty());
            QVERIFY(!TransferTexts::shortReason(failure).isEmpty());
            TransferTaskInfo one = undone(move, 0);
            one.failures << failure;
            QVERIFY2(TransferTexts::result(one).contains(QStringLiteral("«звіт.pdf»")),
                     qPrintable(TransferTexts::result(one)));
        }
    }
};

QTEST_GUILESS_MAIN(TestTransferTexts)
#include "tst_transfer_texts.moc"
