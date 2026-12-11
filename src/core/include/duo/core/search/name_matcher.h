#pragma once

#include <QString>

#include <optional>

namespace duo::core {

// The text of the search field as a rule for names (task 035).
//
// A name matches when it contains the text, any letter case (Unicode case folding: "ЗВІТ"
// finds "звіт"), both compared in Unicode NFC. The whole name is matched, extension included.
// With * (any run of characters, also none) or ? (one character) in the text, the whole name
// must match the pattern ("*.pdf", "звіт_202?"). An empty text matches every name.
// Copyable and thread-safe to use (const).
class NameMatcher
{
public:
    NameMatcher() = default;
    explicit NameMatcher(const QString &text);

    const QString &text() const { return m_text; }
    bool isEmpty() const { return m_folded.isEmpty(); }
    bool hasWildcards() const { return m_wildcards; }

    // `name` as written on disk (any normalization form).
    bool matches(const QString &name) const;
    // The same, for a name that is already NFC and case folded (foldName()).
    bool matchesFolded(const QString &foldedName) const;

    // The part of `name` the text was found in (start, length), to draw it marked. Nothing
    // with wildcards, for an empty text, when the name does not match, or when the name is not
    // in NFC (its characters would not line up with the shown ones).
    struct Part
    {
        qsizetype start = 0;
        qsizetype length = 0;
    };
    std::optional<Part> matchedPart(const QString &name) const;

    // `name` in NFC, case folded: what matchesFolded() takes. Simple case folding keeps the
    // length, so positions in the result are positions in the NFC name.
    static QString foldName(const QString &name);

private:
    QString m_text;
    QString m_folded;
    bool m_wildcards = false;
};

} // namespace duo::core
