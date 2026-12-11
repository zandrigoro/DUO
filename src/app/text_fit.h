#pragma once

#include <QString>
#include <QStringList>

#include <functional>

namespace duo::app {

// A line of text and what matters in it when there is no room for all of it (024-fix-1).
struct TextToFit
{
    QString text;
    qsizetype head = 0;   // the first characters, in the accent (their own font and colour)
    qsizetype places = 0; // the first characters say from where and where to: cut last
    qsizetype tail = 0;   // the last characters (a reason) stay whole, if they fit
    QStringList names{};  // parts of the text, with their quotation marks, that may lose their middle

    bool operator==(const TextToFit &) const = default;
};

struct FittedText
{
    QString text;
    qsizetype head = 0;
};

// `name`, in its quotation marks, with at most `length` characters: "«Нові знімки з…2026»". It
// never keeps less than its first 8 and last 6 characters.
QString shortenedMiddle(const QString &name, qsizetype length);

// The text for `width`. `measure` gives the width of a text whose first characters are strong.
// With `places` the part between them and the tail goes first, then the middles of the names,
// then the end of the tail; without them the names go first. No widgets here, so the tests check the rules themselves.
FittedText fitText(const TextToFit &line, int width,
                   const std::function<int(const QString &text, qsizetype head)> &measure);

} // namespace duo::app
