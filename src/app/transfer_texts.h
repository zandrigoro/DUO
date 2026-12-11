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
    // The question before DUO closes while tasks work or wait (task 034): "Copying is still running:
    // 3.0 GB of 12.0 GB"; several tasks are counted. Only the active ones of `tasks` count.
    static QString stillRunning(const QList<core::TransferTaskInfo> &tasks);
    static QString stopAndClose();   // its button that stops the tasks
    static QString stopAndCloseText();
    static QString doNotClose();     // its default button
    static QString doNotCloseText();
    static QString quoted(const QString &name); // "«звіт.pdf»"
    // "11,446" in English, "11 446" (a thin space) in Ukrainian: QLocale of the language (task 033).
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
        State state = State::Idle;
        // One sentence (task 033, docs/TEXTS.md): "Copying from “Videos” to “Archive”: 4 folders, 24 files".
        QString text;
        qsizetype places = 0; // how many characters at its start reach the end of the last place name
        qsizetype tail = 0;   // how many at its end come after the colon: what or why
        QStringList names;    // the folders in it, in quotation marks
        QString bytes;   // "0 Б з 15,0 МБ"
        QString percent; // "47%"
        QString left;    // "ще ~2 хв"
        QString toolTip; // the full paths; while running also the file and the speed
        bool coloured = false; // waits for the user or failed: the whole sentence in orange
        bool details = false;  // " · Подробиці" follows
        // How many characters at the start of `text` are in the orange accent: all or none.
        qsizetype accent() const { return coloured ? text.size() : 0; }
        // `reason`: what follows the colon is why (a result), kept whole while it fits; at work it
        // is the counts, which go first when there is no room (024-fix-1).
        void setText(const QString &sentence, const QStringList &placeNames, bool reason = false);
    };
    static Row row(const core::TransferTaskInfo &task);
    // The widest texts the columns of the numbers must hold ("999,9 ГБ з 999,9 ГБ", "100%", "ще ~59 хв").
    static QStringList widestBytes();
    static QString widestPercent();
    static QString widestLeft();
    static QString detailsLink(); // "Подробиці"

    // ---- The status bar

    // A line of the status bar: one sentence, in orange from the first word to the end or not at all.
    struct Line
    {
        QString text;
        bool coloured = false;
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

    // Every result is one sentence (task 033, docs/TEXTS.md): what happened, from where to where, then
    // after a colon what exactly or why. Never a zero (task 024):
    // "Copied 137 of 250 files from “Photos” to “Archive”: the other 113 are already there",
    // "Cancelled copying from “Temp” to “1111”: 11,446 of 1,133,750 were copied",
    // "Could not copy 1 of 12 files from “Reports” to “USB drive”, for two different reasons".
    static Line resultLine(const core::TransferTaskInfo &task);
    static QString result(const core::TransferTaskInfo &task) { return resultLine(task).text; }
    static QString nothingMoved(const QString &why); // "Nothing moved: the files are already in this folder"
    static QString sameFolder();   // "it is the same folder"
    static QString youCancelled(); // "you cancelled"
    static QString cancelledCopying(); // "Cancelled copying": the user closed the F5 name box
    static QString differentReasons(qsizetype reasons); // "for two different reasons"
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
    // The same after "copying", "the copy of": "копіювання 3 файлів".
    static QString filesAndFoldersOf(qint64 files, qint64 folders);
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
    static QString fromTo(const core::TransferTaskInfo &task); // "from “Маки” to “Мальви”"
    static QStringList placeNames(const core::TransferTaskInfo &task);
    // What was done of what was chosen.
    struct Part
    {
        qint64 done = 0;
        qint64 total = 0;
    };
    static Part partOf(const core::TransferTaskInfo &task);
    static QString ofAll(const core::TransferTaskInfo &task);                          // "30 of 50"
    static QString ofFiles(const core::TransferTaskInfo &task, qint64 part, qint64 total); // "3 of 40 files"
    static qint64 sumFiles(const core::TransferTaskInfo &task);
    static qint64 sumFolders(const core::TransferTaskInfo &task);
    static State stateOf(const core::TransferTaskInfo &task);
    // The sentence of a task at work, and what follows its colon ("4 files", "waiting for its turn").
    static QString runningText(const core::TransferTaskInfo &task, const QString &after);
    static QString runningAfter(const core::TransferTaskInfo &task);
    static Row severalTasks(const QList<const core::TransferTaskInfo *> &active, int *progress);
    // The bytes and the percent of a task that is not finished.
    static void addProgress(const core::TransferTaskInfo &task, Row &row);
    // "copying 12 files", "creating the folder “Рахунки”"; "the copy of 12 files" while it runs.
    static QString stepAction(const core::ActionStep &step);
    static QString stepThing(const core::ActionStep &step);
    static Line copyResult(const core::TransferTaskInfo &task);
    static Line deleteResult(const core::TransferTaskInfo &task);
    static Line stepResult(const core::TransferTaskInfo &task);
    // The places of a copy or a move; `named`: with the one object's name.
    static QString route(const core::TransferTaskInfo &task, bool *named);
    static QStringList notes(const core::TransferTaskInfo &task);              // done in another way
    static QList<core::ResultGroup> leftOut(const core::TransferTaskInfo &task); // not done
    static QStringList reasons(const core::TransferTaskInfo &task, bool one);
    static QString reason(const core::TransferTaskInfo &task, core::ResultGroup group, bool alone);
    // The whole reason when nothing was done and there is only this one.
    static QString onlyReason(const core::TransferTaskInfo &task, core::ResultGroup group);
    // The rest, when the line counts what was done: "the other 113 are already there".
    static QString otherReason(const core::TransferTaskInfo &task, core::ResultGroup group);
    static QString intoItself(const core::TransferTaskInfo &task, const QString &name);
    static QString plainReason(const core::TransferFailure &failure);
    static QString problem(const core::TransferTaskInfo &task);
    // One object, as a whole sentence with its name: "“report.pdf” is open in another program".
    static QString failureSentence(const core::TransferFailure &failure);
    // About the object the line names: "it is open in another program".
    static QString namedReason(const core::TransferFailure &failure);
    static QString toolTip(const core::TransferTaskInfo &task);
};

} // namespace duo::app
