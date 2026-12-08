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
    // "Не вдалося: 3 файли".
    static QString failedCount(const core::TransferTaskInfo &task);
    // The calm result of a task that ended well, for the status bar block: "Copied: 371
    // files", "Moved: 1 folder", "Skipped: 371 files", "Copied: 12 files, skipped: 3".
    static QString result(const core::TransferTaskInfo &task);
    static QString problem(const core::TransferProblem &problem);
    static QString error(core::TransferErrorKind kind);
    static QString choice(core::ConflictChoice choice);
    static QString nameProblem(core::NameProblem problem);
    // 0..100, or -1 while the totals are counted.
    static int percent(const core::TransferTaskInfo &task);

private:
    // What the counts of a task count: files, top-level objects, or the one folder moved.
    enum class Unit { Files, Objects, Folder };
    static Unit unit(const core::TransferTaskInfo &task, qint64 count);
};

} // namespace duo::app
