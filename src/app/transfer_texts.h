#pragma once

#include <QCoreApplication>
#include <QString>

#include "duo/core/transfers/transfer_names.h"
#include "duo/core/transfers/transfer_types.h"

namespace duo::app {

// The words of the transfer block and list (task 020): one place, translated.
class TransferTexts
{
    Q_DECLARE_TR_FUNCTIONS(duo::app::TransferTexts)

public:
    static QString size(qint64 bytes);
    static QString speed(double bytesPerSecond);
    static QString duration(qint64 seconds);

    // "Копіювання · 120 файлів → D:\Фото".
    static QString title(const core::TransferTaskInfo &task);
    // The status bar summary of the current task: title · 45% · 12 МБ/с.
    static QString summary(const core::TransferTaskInfo &task);
    // The numbers line of a row: done of total, size, speed, time left; or the result.
    static QString progress(const core::TransferTaskInfo &task);
    // The one line of a task in the list (020-fix-6), before its route: "Переміщення · 6 з 67
    // об'єктів", "Копіювання · рахую…", the result line when it ended, a problem.
    static QString headline(const core::TransferTaskInfo &task);
    // "Telegram Desktop → AZ": the last folder names of the source and the target
    // (core::shortFolderNames).
    static QString route(const core::TransferTaskInfo &task);
    // The full source and target folders, and the file being copied: the line's tooltip.
    static QString routeToolTip(const core::TransferTaskInfo &task);
    // What only a long copy needs, right of the bar: "2,6 МБ з 3,5 МБ · 4,8 МБ/с · ще 1 хв",
    // or "пауза". Empty when nothing applies.
    static QString details(const core::TransferTaskInfo &task);
    // "Не вдалося: 3 файли".
    static QString failedCount(const core::TransferTaskInfo &task);
    // The result line of a finished task (design section 7), short, without the link:
    // "Скопійовано 250", "Скопійовано 137 з 250", "Скопійовано 50 у «9.12.2026 (2)»",
    // "Не скопійовано нічого"; a task that did not start: "Не скопійовано: <reason>".
    static QString result(const core::TransferTaskInfo &task);
    // Something was not done, or replaced, or saved as "(2)": "Подробиці" says what and why.
    static bool hasDetails(const core::TransferTaskInfo &task);
    // result() and, when hasDetails(), " · Подробиці": the line as the status bar shows it.
    static QString resultLine(const core::TransferTaskInfo &task);
    static QString detailsLink(); // "Подробиці"
    // The name of a group of "Подробиці" ("Уже були", "Замінено (старі в Кошику)").
    static QString groupTitle(core::TransferKind kind, core::ResultGroup group);
    // "3 файли", "1 папка", "3 файли і 1 папка".
    static QString objectCount(qint64 files, qint64 folders);
    // The reason a task did not start: "не вистачає місця (потрібно 12 ГБ, вільно 3 ГБ)".
    static QString problem(const core::TransferProblem &problem);
    static QString error(core::TransferErrorKind kind);

    // ---- The question card (design section 3)

    // The numbers of the question for one folder, or for all of them (folder -1).
    struct ConflictSummary
    {
        qint64 folders = 0;        // with a question
        qint64 different = 0;
        qint64 same = 0;
        qint64 fresh = 0;          // new
        qint64 existingFiles = 0;  // in the existing folders
        qint64 incomingFiles = 0;
        qint64 existingNewer = 0;
        bool allMerged = false;    // every folder merges ("Окремою папкою" is possible)
        bool trash = true;
        QString separateName;      // one folder: "9.12.2026 (2)"
    };
    static ConflictSummary summarize(const core::TransferQuestion &question, int folder = -1);
    // 3.2 ("Оновити до новіших") when the folders also hold same files, else 3.1.
    static bool looksUpdated(const ConflictSummary &summary) { return summary.same > 0; }
    // The buttons, in order.
    static QList<core::ConflictOutcome> outcomes(const ConflictSummary &summary);
    static QString outcomeButton(const ConflictSummary &summary, core::ConflictOutcome outcome);
    // What the button does, in numbers: "20 наявних підуть у Кошик, у папці буде 50 нових".
    static QString outcomeText(const ConflictSummary &summary, core::ConflictOutcome outcome);
    // The word the card puts in bold when there is no Trash: "назавжди".
    static QString forGood();

    // 0..100, or -1 while the totals are counted.
    static int percent(const core::TransferTaskInfo &task);

private:
    // What the counts of a task count: files, top-level objects, or the one folder moved.
    enum class Unit { Files, Objects, Folder };
    static Unit unit(const core::TransferTaskInfo &task, qint64 count);
};

} // namespace duo::app
