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
    // "08.12.2026 21:50": the system's short date with the whole year, and the time.
    static QString dateTime(const QDateTime &utc);
    // 0..100, or -1 while the totals are counted.
    static int percent(const core::TransferTaskInfo &task);

    // What the colours say: orange waits, red failed; the others have the colour of any text.
    enum class State { Idle, Running, Waiting, Done, Failed };

    // ---- The task row, also the columns of the status bar

    struct Row
    {
        enum class Tone { Normal, Waiting, Bad }; // the colour of `kind`, the only one
        State state = State::Idle;
        QString kind;    // "Копіювання", "Скопійовано", "Не скопійовано"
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
    };
    static Row row(const core::TransferTaskInfo &task);
    // The widest texts the columns of the numbers must hold ("999,9 ГБ з 999,9 ГБ", "100%", "ще ~59 хв").
    static QStringList widestBytes();
    static QString widestPercent();
    static QString widestLeft();
    static QString detailsLink(); // "Подробиці"

    // ---- The status bar

    // One line. Only the words of the state are strong and may have a colour (024-fix-2).
    struct Line
    {
        QString head; // "Скопійовано", "Не скопійовано:", "Чекає на вашу відповідь:"
        QString rest; // " 30 з 50 · 20 ви пропустили"
        QString text() const { return head + rest; }
        // A whole sentence: the head ends with a ":" before any name; without one there is none.
        static Line of(const QString &sentence);
    };
    struct Status
    {
        State state = State::Idle;
        bool columns = false; // at work: `row` in the columns of the panel, not `line`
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
    // What the status bar says: a question first, then what runs, then the result of task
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

    // What was done and why not all of it, in one line, never with a zero (task 024):
    // "Скопійовано 30 з 50 · 20 ви пропустили", "Не скопійовано «звіт.pdf»: ви пропустили".
    static Line resultLine(const core::TransferTaskInfo &task);
    static QString result(const core::TransferTaskInfo &task) { return resultLine(task).text(); }
    // Nothing was started, or a question of the window was cancelled.
    static QString notCopied(const QString &why);
    static QString notMoved(const QString &why);
    static QString sameFolder();   // "це та сама папка"
    static QString youCancelled(); // "ви скасували"
    // The line cannot say it all: three or more groups, or several objects that failed.
    static bool hasDetails(const core::TransferTaskInfo &task);
    // The name of a group of "Подробиці".
    static QString groupTitle(const core::TransferTaskInfo &task, core::ResultGroup group);
    // "2: немає доступу"; several reasons: one after the other.
    static QString failureSummary(const core::TransferTaskInfo &task);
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
    static QString withRoute(const core::TransferTaskInfo &task, const QString &what);
    // The result of a finished copy or move, for the line and for the row.
    struct Outcome
    {
        bool any = false;   // something was done
        QString object;     // a failure with nothing done: "«звіт.pdf»", "3 файли"
        QString subject;    // "50 файлів з «Маки» у «Мальви»", "30 з 50", "«звіт.pdf»"
        QString rowSubject; // the same for the row and for failures: "30 з 50" has its route there
        QString why;        // "20 ви пропустили"
    };
    // The row of a task that failed: the places, how much of it, why (024-fix-1).
    static void setFailedWhat(const core::TransferTaskInfo &task, const QString &subject, const QString &why, Row &row);
    static Outcome outcomeOf(const core::TransferTaskInfo &task);
    static QString doneSubject(const core::TransferTaskInfo &task);
    static QStringList reasons(const core::TransferTaskInfo &task);
    static QString reason(const core::TransferTaskInfo &task, core::ResultGroup group, bool alone);
    // The whole reason when nothing was done and there is only this one.
    static QString onlyReason(const core::TransferTaskInfo &task, core::ResultGroup group);
    static QString intoItself(const core::TransferTaskInfo &task, const QString &name);
    static QString failureReason(const core::TransferTaskInfo &task);
    static QString ofAll(const core::TransferTaskInfo &task); // "30 з 50"
    static State stateOf(const core::TransferTaskInfo &task);
    static QString waitingFor(const core::TransferTaskInfo &task);
    static QString fromCloud(const QString &name); // "з OneDrive", "з хмари"
    static Row severalTasks(const QList<const core::TransferTaskInfo *> &active, int *progress);
    // Queued, paused, counting, the bytes and the percent of a task that is not finished.
    static void addProgress(const core::TransferTaskInfo &task, Row &row);
    // The Delete tasks (task 022).
    static Row deleteRow(const core::TransferTaskInfo &task);
    static Line deleteResult(const core::TransferTaskInfo &task);
    static QString deleteRoute(const core::TransferTaskInfo &task, const QString &what);
    static QString alsoForGood(const core::ResultGroupInfo &group);
    static QString plainReason(const core::TransferFailure &failure);
    static QString notDeleted(const core::TransferTaskInfo &task);
    static QString notDeletedObjects(const core::TransferTaskInfo &task); // "3 файли з «Маки»"
    static QString problem(const core::TransferTaskInfo &task);
    // One object, as a whole sentence with its name: "«звіт.pdf» після цього змінено".
    static QString failureSentence(const core::TransferFailure &failure);
    // The Undo and Redo tasks (task 025).
    static Row stepRow(const core::TransferTaskInfo &task);
    static Line stepResult(const core::TransferTaskInfo &task);
    static QString stepReasons(const core::TransferTaskInfo &task);
    static QString toolTip(const core::TransferTaskInfo &task);
};

} // namespace duo::app
