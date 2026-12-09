#pragma once

#include <QCoreApplication>
#include <QList>
#include <QString>

#include "duo/core/transfers/conflict_list_model.h"
#include "duo/core/transfers/transfer_types.h"

namespace duo::app {

// The words of the transfers: the task rows, the card, the windows and the status bar, as in
// the approved mockup (task 021, docs/design/mockups/transfer-panel.dc.html). One place,
// translated. No widgets here, so the tests read the same texts the window shows.
class TransferTexts
{
    Q_DECLARE_TR_FUNCTIONS(duo::app::TransferTexts)

public:
    static QString size(qint64 bytes);
    // "08.12.2026 21:50": the system's short date with the whole year, and the time.
    static QString dateTime(const QDateTime &utc);
    // 0..100, or -1 while the totals are counted.
    static int percent(const core::TransferTaskInfo &task);

    // ---- The task row

    struct Row
    {
        enum class Tone { Normal, Quiet, Bad };
        QString kind;    // "Копіювання", "Скопійовано", "Не скопійовано"
        QString what;    // "1 папку, 50 файлів з «Маки» у «Мальви»"
        qsizetype tail = 0; // how many characters at the end of `what` say why ("· 2: немає доступу")
        QString bytes;   // "0 Б з 15,0 МБ"
        QString percent; // "47%"
        QString toolTip; // the full paths; while running also the file, the speed, the time left
        Tone tone = Tone::Normal;
        bool details = false; // " · Подробиці" follows
    };
    static Row row(const core::TransferTaskInfo &task);
    // Every text the first column can have (its width is the same in all rows).
    static QStringList rowKinds();
    static QString detailsLink(); // "Подробиці"

    // ---- The status bar

    struct Status
    {
        enum class Tone { Ready, Running, Waiting, Failed, Finished };
        Tone tone = Tone::Ready;
        QString text;
        QString button;   // "Вирішити", "Переглянути", or empty
        quint64 task = 0; // the task it speaks of
    };
    // What the status bar says: a question first, then a failure, then what runs, then the
    // result of task `result` (0: none to show), else "Готово".
    static Status status(const QList<core::TransferTaskInfo> &tasks, quint64 result);

    // ---- Results and failures

    // "Скопійовано 30 з 50", "Скопійовано 50 у «9.12.2026 (2)»"; with failures also their
    // reasons; a task that did not start: "Не скопійовано: <reason>".
    static QString result(const core::TransferTaskInfo &task);
    // Something was not done, or replaced, or saved as "(2)": "Подробиці" says what and why.
    static bool hasDetails(const core::TransferTaskInfo &task);
    // The name of a group of "Подробиці".
    static QString groupTitle(const core::TransferTaskInfo &task, core::ResultGroup group);
    // "2: немає доступу"; several reasons: one after the other.
    static QString failureSummary(const core::TransferTaskInfo &task);
    // "3 файли і 1 папку": what a Delete takes (task 022).
    static QString filesAndFolders(qint64 files, qint64 folders);
    static QString shortReason(const core::TransferFailure &failure);
    static QString error(core::TransferErrorKind kind);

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
    static QString continueText(const Summary &summary, const core::ConflictMarkCounts &counts);
    static QString oldOnes(const Summary &summary, bool sayWhy);
    // `sentence`, without its full stop, and why: the disk has no Trash.
    static QString noTrashHere(const Summary &summary, const QString &sentence);

    static QString speed(double bytesPerSecond);
    static QString duration(qint64 seconds);
    static QString objects(const core::TransferTaskInfo &task);
    static QString withRoute(const core::TransferTaskInfo &task, const QString &what);
    static QString doneCount(const core::TransferTaskInfo &task);
    // Queued, paused, counting, the bytes and the percent of a task that is not finished.
    static void addProgress(const core::TransferTaskInfo &task, Row &row);
    // The Delete tasks (task 022).
    static Row deleteRow(const core::TransferTaskInfo &task);
    static QString deleteResult(const core::TransferTaskInfo &task);
    static QString deleteRoute(const core::TransferTaskInfo &task, const QString &what);
    static QString notDeleted(const core::TransferTaskInfo &task);
    static QString problem(const core::TransferTaskInfo &task);
    static QString toolTip(const core::TransferTaskInfo &task);
};

} // namespace duo::app
