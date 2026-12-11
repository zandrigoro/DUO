#pragma once

#include <QCoreApplication>
#include <QList>
#include <QString>

#include "duo/core/transfers/conflict_list_model.h"
#include "duo/core/transfers/transfer_types.h"

namespace duo::app {

// The words of the transfers: the task rows, the card, the windows and the status bar, as in
// the approved mockup (tasks 021 and 024, docs/design/mockups/transfer-panel.dc.html). One place,
// translated. No widgets here, so the tests read the same texts the window shows.
class TransferTexts
{
    Q_DECLARE_TR_FUNCTIONS(duo::app::TransferTexts)

public:
    static QString size(qint64 bytes);
    static QString quoted(const QString &name); // "«звіт.pdf»"
    // "1 133 750": a thin space between the thousands (task 033), in every language.
    static QString count(qint64 number);
    // `text` with the first `number` in it written as count() does: for the plural forms of tr().
    static QString withCount(QString text, qint64 number);
    // "08.12.2026 21:50": the system's short date with the whole year, and the time.
    static QString dateTime(const QDateTime &utc);
    // 0..100, or -1 while the totals are counted.
    static int percent(const core::TransferTaskInfo &task);

    // What the colours say: orange waits for an answer or failed; the others have the colour of
    // any text (task 033: no red, nothing bold).
    enum class State { Idle, Running, Waiting, Done, Failed };

    // ---- The task row, also the columns of the status bar

    struct Row
    {
        // In the orange accent: Waiting, the whole text; Bad, the verb and the places.
        enum class Tone { Normal, Waiting, Bad };
        State state = State::Idle;
        QString kind;    // "Копіювання", "Скопійовано", "Не скопійовано", "Скасовано копіювання"
        QString what;    // "з «Маки» у «Мальви» · 1 папка, 50 файлів"
        qsizetype places = 0; // how many characters at its start say from where and where to
        qsizetype tail = 0;   // how many at its end say why ("· 2: немає доступу")
        QStringList names;    // the folders in it, in quotation marks
        QString bytes;   // "0 Б з 15,0 МБ"
        QString percent; // "47%"
        QString left;    // "ще ~2 хв"
        QString toolTip; // the full paths; while running also the file and the speed
        Tone tone = Tone::Normal;
        bool details = false; // " · Подробиці" follows
        // As it is shown: the verb, a space, what it is about.
        QString text() const { return what.isEmpty() ? kind : kind + QLatin1Char(' ') + what; }
        // How many characters at the start of text() are in the orange accent.
        qsizetype accent() const;
    };
    static Row row(const core::TransferTaskInfo &task);
    // The widest texts the columns of the numbers must hold ("999,9 ГБ з 999,9 ГБ", "100%", "ще ~59 хв").
    static QStringList widestBytes();
    static QString widestPercent();
    static QString widestLeft();
    static QString detailsLink(); // "Подробиці"

    // ---- The status bar

    // One line. Only its head may have a colour; nothing is bold (task 033).
    struct Line
    {
        QString head; // in the accent: "Не скопійовано з «Звіти» у «Флешка»", "Не перейменовано:"
        QString rest; // " · 1 з 12 · 2 причини"
        QString text() const { return head + rest; }
        // A whole sentence: the head ends with a ":" before any name; without one there is none.
        static Line of(const QString &sentence);
    };
    struct Status
    {
        State state = State::Idle;
        bool columns = false; // at work or waiting: `row` in the columns of the panel, not `line`
        Row row;
        int progress = 0;     // 0..100, the line on the top edge
        int active = 0;       // how many tasks `row` speaks of
        Line line;
        QStringList names;    // the folders in it, in quotation marks
        QString toolTip;
        bool details = false; // "Подробиці" after the line
        bool retry = false;   // "Повторити" after the line
        bool close = false;   // "×" after the line: a failure
        quint64 task = 0;     // the task it speaks of; several: the first one
    };
    // What the status bar says: a question first (its row), then what runs, then the result of task
    // `result` (0: none to show), else nothing.
    static Status status(const QList<core::TransferTaskInfo> &tasks, quint64 result);
    static QString retryLink(); // "Повторити"

    // ---- Undo and redo (task 025)

    static QString undoLink(); // "Скасувати"
    static QString redoLink(); // "Повторити дію"
    // "перемістити 12 файлів"
    static QString stepName(const core::ActionStep &step);
    // "Скасувати: перемістити 12 файлів", for the menu and the tooltips; nullptr: only "Скасувати".
    static QString stepCommand(const core::ActionStep *step, bool redo);
    static QString nothingToDo(bool redo); // "Нічого скасовувати"
    static QString stepBusy(bool redo);    // an undo or a redo still runs

    // ---- Results and failures

    // One rule for every result (task 033): what happened · from where to where · numbers · one
    // reason (several: how many) · then "Подробиці". Never a zero (task 024):
    // "Скопійовано з «Фото» у «Архів» · 137 з 250 · 113 пропущено: такі самі вже є",
    // "Скасовано копіювання з «Temp» у «1111» · скопійовано 11 446 з 1 133 750",
    // "Не скопійовано з «Звіти» у «Флешка» · 1 з 12 · 2 причини".
    static Line resultLine(const core::TransferTaskInfo &task);
    static QString result(const core::TransferTaskInfo &task) { return resultLine(task).text(); }
    // Nothing was started, or a question of the window was cancelled.
    static QString notCopied(const QString &why);
    static QString notMoved(const QString &why);
    static QString sameFolder();   // "це та сама папка"
    static QString youCancelled(); // "ви скасували"
    static QString cancelledCopying(); // "Скасовано копіювання": the user closed the F5 name box
    // There is more to see than the line says: anything not plainly done, or a cancel after some
    // was done. Not for one object: its line says it all.
    static bool hasDetails(const core::TransferTaskInfo &task);
    // The name of a group of "Подробиці".
    static QString groupTitle(const core::TransferTaskInfo &task, core::ResultGroup group);
    // The reasons of the failures, each once: "немає доступу", "«звіт.pdf» відкритий в іншій програмі".
    // `named`: the line names the one object already, so a reason about it does not.
    static QStringList failureReasons(const core::TransferTaskInfo &task, bool named);
    // "3 файли і 1 папку": what a Delete takes (task 022).
    static QString filesAndFolders(qint64 files, qint64 folders);
    static QString objectCount(qint64 folders, qint64 files); // "1 папка, 50 файлів"
    static QString shortReason(const core::TransferFailure &failure);
    static QString error(core::TransferErrorKind kind);
    // After it: the unfinished copy that could not be removed.
    static QString leftOver(const QString &path);

    // ---- The question card

    struct Fact
    {
        enum class Link { None, Conflicts, NewNames };
        QString count; // "20 файлів"
        QString text;
        Link link = Link::None;
    };
    struct Choice
    {
        core::ConflictOutcome outcome = core::ConflictOutcome::Existing;
        QString button;
        QString text; // what it does, in numbers; may contain forGood()
    };
    struct Card
    {
        QString title;
        bool oneFile = false; // the two versions are shown instead of the facts
        QList<Fact> facts;
        QString question;
        QList<Choice> choices;
        QString note;
    };
    // `marks`: the rows marked in the list window (empty: none).
    static Card card(const core::TransferTaskInfo &task, const QList<core::KeepVersions> &marks = {});
    // The words the card puts in bold orange when there is no Trash: "буде видалено назавжди".
    static QString forGood();

    // ---- The list windows

    static QString conflictListTitle(qint64 files);
    static QString newNamesTitle(qint64 files);
    // "Вибрано окремо: 5; решта 15 — за кнопкою на картці".
    static QString conflictListFooter(const core::ConflictMarkCounts &counts, qint64 files);

private:
    // The numbers of a question, all its folders together.
    struct Summary;
    static Summary summarize(const core::TransferTaskInfo &task);
    static QString cardTitle(const Summary &summary);
    static QString cardNote(const Summary &summary);
    static QList<Fact> cardFacts(const Summary &summary, const core::ConflictMarkCounts &counts);
    static QList<core::ConflictOutcome> outcomes(const Summary &summary);
    static QString outcomeButton(core::ConflictOutcome outcome);
    static QString outcomeText(const Summary &summary, core::ConflictOutcome outcome, int marked);
    static QString oneFileText(const Summary &summary, core::ConflictOutcome outcome);
    static Card identicalCard(const core::TransferTaskInfo &task);
    static QString continueText(const Summary &summary, const core::ConflictMarkCounts &counts);
    static QString oldOnes(const Summary &summary, bool sayWhy);
    // `sentence`, without its full stop, and why: the disk has no Trash.
    static QString noTrashHere(const Summary &summary, const QString &sentence);

    static QString speed(double bytesPerSecond);
    static QString duration(qint64 seconds);
    static QString objects(const core::TransferTaskInfo &task);     // "1 папку, 50 файлів"
    static QString places(const core::TransferTaskInfo &task);      // "з «Маки» у «Мальви»", "з «Маки» у Кошик"
    static QStringList placeNames(const core::TransferTaskInfo &task);
    // A finished task, in the parts of the rule of task 033.
    struct Result
    {
        QString verdict;  // "Скопійовано", "Скасовано копіювання", "Не скопійовано"
        bool colon = false; // an undo: "Скасовано: перемістити 12 файлів"
        QString places;   // "з «Маки» у «Мальви»", "«звіт.pdf» з «Завантаження» у «Documents»"
        QString numbers;  // "137 з 250", "скопійовано 19 з 24", "50 файлів"
        QStringList reasons;
        bool accent = false; // a failure: the verdict and the places in the orange accent
        QString reason() const; // the one reason, or how many
    };
    static Result finishedResult(const core::TransferTaskInfo &task);
    static QString verdict(const core::TransferTaskInfo &task, bool cancelled, bool done);
    static QString route(const core::TransferTaskInfo &task, bool *named);
    static QString numbers(const core::TransferTaskInfo &task, bool cancelled, bool one);
    static QStringList reasons(const core::TransferTaskInfo &task, bool one);
    static QString reason(const core::TransferTaskInfo &task, core::ResultGroup group, bool alone);
    // The whole reason when nothing was done and there is only this one.
    static QString onlyReason(const core::TransferTaskInfo &task, core::ResultGroup group);
    static QString intoItself(const core::TransferTaskInfo &task, const QString &name);
    static QString ofAll(const core::TransferTaskInfo &task); // "30 з 50"
    static State stateOf(const core::TransferTaskInfo &task);
    static QString fromCloud(const QString &name); // "з OneDrive", "з хмари"
    static Row severalTasks(const QList<const core::TransferTaskInfo *> &active, int *progress);
    // Queued, paused, counting, the bytes and the percent of a task that is not finished.
    static void addProgress(const core::TransferTaskInfo &task, Row &row);
    static QString alsoForGood(const core::ResultGroupInfo &group);
    static QString plainReason(const core::TransferFailure &failure);
    static QString problem(const core::TransferTaskInfo &task);
    // One object, as a whole sentence with its name: "«звіт.pdf» після цього змінено".
    static QString failureSentence(const core::TransferFailure &failure);
    static QString toolTip(const core::TransferTaskInfo &task);
};

} // namespace duo::app
