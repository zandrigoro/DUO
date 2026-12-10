#include "text_fit.h"

#include <algorithm>

namespace duo::app {

namespace {

constexpr qsizetype kFirst = 9; // 8 characters and the quotation mark
constexpr qsizetype kLast = 7;  // 6 and the mark
constexpr qsizetype kShortest = kFirst + 1 + kLast;
constexpr QChar kEllipsis(0x2026);

// `line` with every name at most `length` long.
TextToFit withShortNames(TextToFit line, qsizetype length)
{
    for (const QString &name : std::as_const(line.names)) {
        const QString shorter = shortenedMiddle(name, length);
        const qsizetype at = shorter == name ? -1 : line.text.indexOf(name);
        if (at < 0)
            continue;
        const qsizetype end = at + name.size();
        const qsizetype less = name.size() - shorter.size();
        if (end <= line.head)
            line.head -= less;
        if (end <= line.places)
            line.places -= less;
        if (at >= line.text.size() - line.tail)
            line.tail -= less;
        line.text.replace(at, name.size(), shorter);
    }
    return line;
}

// The largest of `from`..`to` with a true `ok`, which is true up to some value; `from` if none.
qsizetype largest(qsizetype from, qsizetype to, const std::function<bool(qsizetype)> &ok)
{
    while (from < to) {
        const qsizetype middle = from + (to - from + 1) / 2;
        if (ok(middle))
            from = middle;
        else
            to = middle - 1;
    }
    return from;
}

} // namespace

QString shortenedMiddle(const QString &name, qsizetype length)
{
    length = std::max(length, kShortest);
    if (name.size() <= length)
        return name;
    qsizetype last = std::max(kLast, (length - 1) * kLast / (kFirst + kLast));
    qsizetype first = length - 1 - last;
    if (name.at(first - 1).isHighSurrogate()) // never half a character
        --first;
    if (name.at(name.size() - last).isLowSurrogate())
        --last;
    return name.left(first) + kEllipsis + name.right(last);
}

FittedText fitText(const TextToFit &line, int width,
                   const std::function<int(const QString &text, qsizetype head)> &measure)
{
    if (measure(line.text, line.head) <= width)
        return {line.text, line.head};

    // What must fit before the names get shorter: all of it, or the places and the tail.
    const auto fits = [&](const TextToFit &cut) {
        if (cut.places == 0)
            return measure(cut.text, cut.head) <= width;
        return measure(cut.text.left(cut.places) + kEllipsis + cut.text.right(cut.tail), cut.head) <= width;
    };
    qsizetype longest = kShortest;
    for (const QString &name : line.names)
        longest = std::max(longest, name.size());
    const auto shortened = [&](const TextToFit &whole) {
        return withShortNames(
            whole, largest(kShortest, longest, [&](qsizetype length) { return fits(withShortNames(whole, length)); }));
    };
    TextToFit cut = shortened(line);
    if (cut.places > 0 && cut.tail > 0 && !fits(cut)) {
        // Not even the places and the reason: no counts, and the end of the reason is cut.
        cut.text = cut.text.left(cut.places) + cut.text.right(cut.tail);
        cut.tail = 0;
    }
    if (measure(cut.text, cut.head) <= width)
        return {cut.text, cut.head};

    // Then the end of the text, before the tail.
    const auto tail = [&] { return cut.text.right(cut.tail); };
    if (cut.tail > 0 && width - measure(tail(), 0) <= width / 5)
        cut.tail = 0;
    const QString body = cut.text.chopped(cut.tail);
    const qsizetype kept = largest(0, body.size(), [&](qsizetype length) {
        return measure(body.left(length) + kEllipsis + tail(), std::min(cut.head, length)) <= width;
    });
    QString start = body.left(kept);
    if (!start.isEmpty() && start.back().isHighSurrogate())
        start.chop(1);
    while (!start.isEmpty() && (start.back().isSpace() || start.back() == QChar(0x00b7))) // " · "
        start.chop(1);
    return {start + kEllipsis + tail(), std::min(cut.head, start.size())};
}

} // namespace duo::app
