#pragma once

#include <QString>
#include <QStringList>

namespace duo::core::platform {

// The answer of a small command of the system ("open", "xdg-open").
struct CommandAnswer
{
    bool started = false;
    bool finished = false; // false: it still works, and is left to
    int exitCode = 0;
    QString output = {}; // what it wrote, if asked for
    QString error = {};  // why it did not start
};

enum class CommandOutput {
    None, // a program it starts may go on writing after DUO: nothing of DUO's is given to it
    Out,
    Errors,
};

// Runs `program` in a session of its own, so closing DUO or its terminal does not close what it
// started, and waits at most `waitMs`.
CommandAnswer runCommand(const QString &program, const QStringList &arguments, CommandOutput output, int waitMs);

} // namespace duo::core::platform
