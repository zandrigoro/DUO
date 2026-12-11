#include "duo/core/search/name_matcher.h"

namespace duo::core {

namespace {

// `name` against the pattern `pattern`, both folded: * any run, ? one character. Iterative,
// with one back-track point (the last *), so it is linear for typical patterns.
bool wildcardMatch(QStringView name, QStringView pattern)
{
    qsizetype n = 0;
    qsizetype p = 0;
    qsizetype starP = -1;
    qsizetype starN = 0;
    while (n < name.size()) {
        if (p < pattern.size() && (pattern[p] == QLatin1Char('?') || pattern[p] == name[n])) {
            ++n;
            ++p;
        } else if (p < pattern.size() && pattern[p] == QLatin1Char('*')) {
            starP = p++;
            starN = n;
        } else if (starP >= 0) {
            p = starP + 1;
            n = ++starN;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == QLatin1Char('*'))
        ++p;
    return p == pattern.size();
}

} // namespace

NameMatcher::NameMatcher(const QString &text)
    : m_text(text)
    , m_folded(foldName(text))
    , m_wildcards(text.contains(QLatin1Char('*')) || text.contains(QLatin1Char('?')))
{
}

QString NameMatcher::foldName(const QString &name)
{
    return name.normalized(QString::NormalizationForm_C).toCaseFolded();
}

bool NameMatcher::matches(const QString &name) const
{
    if (m_folded.isEmpty())
        return true;
    return matchesFolded(foldName(name));
}

bool NameMatcher::matchesFolded(const QString &foldedName) const
{
    if (m_folded.isEmpty())
        return true;
    if (m_wildcards)
        return wildcardMatch(foldedName, m_folded);
    return foldedName.contains(m_folded);
}

std::optional<NameMatcher::Part> NameMatcher::matchedPart(const QString &name) const
{
    if (m_folded.isEmpty() || m_wildcards)
        return std::nullopt;
    const QString folded = foldName(name);
    // Only when the shown characters line up with the folded ones.
    if (folded.size() != name.size() || name.normalized(QString::NormalizationForm_C) != name)
        return std::nullopt;
    const qsizetype at = folded.indexOf(m_folded);
    if (at < 0)
        return std::nullopt;
    return Part{at, m_folded.size()};
}

} // namespace duo::core
