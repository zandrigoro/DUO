#include "unix_open_command.h"

#include <QProcess>

#include <memory>

namespace duo::core::platform {

CommandAnswer runCommand(const QString &program, const QStringList &arguments, CommandOutput output, int waitMs)
{
    auto process = std::make_unique<QProcess>();
    process->setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    process->setStandardInputFile(QProcess::nullDevice());
    if (output != CommandOutput::Out)
        process->setStandardOutputFile(QProcess::nullDevice());
    if (output != CommandOutput::Errors)
        process->setStandardErrorFile(QProcess::nullDevice());
    process->start(program, arguments);
    CommandAnswer answer;
    answer.started = process->waitForStarted(waitMs);
    if (!answer.started) {
        answer.error = process->errorString();
        return answer;
    }
    answer.finished = process->waitForFinished(waitMs) || process->state() == QProcess::NotRunning;
    if (!answer.finished) {
        // It runs the program itself until that is closed (xdg-open without a desktop). Never
        // destroyed: the destructor of QProcess would kill it.
        static_cast<void>(process.release());
        return answer;
    }
    answer.exitCode = process->exitStatus() == QProcess::NormalExit ? process->exitCode() : -1;
    if (output != CommandOutput::None)
        answer.output = QString::fromUtf8(output == CommandOutput::Out ? process->readAllStandardOutput()
                                                                       : process->readAllStandardError())
                            .trimmed();
    return answer;
}

} // namespace duo::core::platform
