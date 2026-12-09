#include "duo/core/targets/target_comparer.h"

#include "duo/core/platform/path_case.h"

#include <QDir>
#include <QFileInfo>

namespace duo::core {

namespace {

QString nfc(const QString &text)
{
    return text.normalized(QString::NormalizationForm_C);
}

QString canonicalUrl(const QUrl &url)
{
    // QUrl already lowercases scheme and host when it parses; the path keeps its case.
    return nfc(url.adjusted(QUrl::NormalizePathSegments).toString(QUrl::FullyEncoded));
}

} // namespace

TargetComparer::TargetComparer(CaseRule caseRule, LinkMode linkMode)
    : m_caseRule(std::move(caseRule)), m_linkMode(linkMode)
{
}

const TargetComparer &TargetComparer::standard()
{
    static const TargetComparer comparer(&platform::defaultPathCaseSensitivity, LinkMode::Keep);
    return comparer;
}

const TargetComparer &TargetComparer::resolvingLinks()
{
    static const TargetComparer comparer(&platform::defaultPathCaseSensitivity,
                                         LinkMode::Resolve);
    return comparer;
}

bool TargetComparer::equals(const Target &a, const Target &b) const
{
    if (a.kind() != b.kind())
        return false;

    switch (a.kind()) {
    case TargetKind::Folder:
        return pathsEqual(a.as<FolderTarget>()->path, b.as<FolderTarget>()->path);
    case TargetKind::Search: {
        const auto *x = a.as<SearchTarget>();
        const auto *y = b.as<SearchTarget>();
        return pathsEqual(x->rootPath, y->rootPath) && nfc(x->query) == nfc(y->query);
    }
    case TargetKind::Collection:
        return a.as<CollectionTarget>()->id == b.as<CollectionTarget>()->id;
    case TargetKind::File:
        return pathsEqual(a.as<FileTarget>()->path, b.as<FileTarget>()->path);
    case TargetKind::Application: {
        const auto *x = a.as<ApplicationTarget>();
        const auto *y = b.as<ApplicationTarget>();
        if (!pathsEqual(x->path, y->path) || x->arguments.size() != y->arguments.size())
            return false;
        for (qsizetype i = 0; i < x->arguments.size(); ++i) {
            if (nfc(x->arguments[i]) != nfc(y->arguments[i]))
                return false;
        }
        return true;
    }
    case TargetKind::Url:
        return canonicalUrl(a.as<UrlTarget>()->url) == canonicalUrl(b.as<UrlTarget>()->url);
    }
    return false;
}

bool TargetComparer::pathsEqual(const QString &a, const QString &b) const
{
    const QString na = normalizedPath(a);
    const QString nb = normalizedPath(b);
    const bool sensitive =
        m_caseRule(na) == Qt::CaseSensitive || m_caseRule(nb) == Qt::CaseSensitive;
    return QString::compare(na, nb, sensitive ? Qt::CaseSensitive : Qt::CaseInsensitive) == 0;
}

QString TargetComparer::firstSegmentBelow(const QString &ancestor, const QString &path) const
{
    const QString na = normalizedPath(ancestor);
    const QString np = normalizedPath(path);
    if (na.isEmpty() || np.isEmpty())
        return {};
    const QString prefix = na.endsWith(QLatin1Char('/')) ? na : na + QLatin1Char('/');
    const bool sensitive =
        m_caseRule(na) == Qt::CaseSensitive || m_caseRule(np) == Qt::CaseSensitive;
    if (np.size() <= prefix.size()
        || !np.startsWith(prefix, sensitive ? Qt::CaseSensitive : Qt::CaseInsensitive))
        return {};
    return np.mid(prefix.size()).section(QLatin1Char('/'), 0, 0);
}

bool TargetComparer::isAtOrInside(const QString &ancestor, const QString &path) const
{
    return pathsEqual(ancestor, path) || !firstSegmentBelow(ancestor, path).isEmpty();
}

QString TargetComparer::renamedPath(const QString &path, const QString &from, const QString &to) const
{
    if (path.isEmpty() || !isAtOrInside(from, path))
        return {};
    // The names below `from`, as `path` writes them (not normalized: Linux tells NFC from NFD).
    const QStringList parts = QDir::cleanPath(path).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    const qsizetype above = QDir::cleanPath(from).split(QLatin1Char('/'), Qt::SkipEmptyParts).size();
    QString result = QDir::cleanPath(to);
    for (qsizetype i = above; i < parts.size(); ++i)
        result += (result.endsWith(QLatin1Char('/')) ? QString() : QStringLiteral("/")) + parts[i];
    return result;
}

QString TargetComparer::normalizedPath(const QString &path) const
{
    // cleanPath: resolves "." and "..", unifies separators, drops trailing separators
    // (keeps "/" and "C:/"). No disk access.
    QString result = QDir::cleanPath(nfc(path));
    if (m_linkMode == LinkMode::Resolve && QDir::isAbsolutePath(result))
        result = nfc(resolveLinks(result));
    return result;
}

QString TargetComparer::pathKey(const QString &path) const
{
    const QString normalized = normalizedPath(path);
    return m_caseRule(normalized) == Qt::CaseSensitive ? normalized : normalized.toCaseFolded();
}

QString TargetComparer::resolveLinks(const QString &cleanAbsolutePath) const
{
    // canonicalFilePath follows every link in every segment, but is empty for a path that
    // does not exist (or is a link loop). Then resolve the longest existing parent and
    // append the rest as written.
    QStringList rest;
    QString current = cleanAbsolutePath;
    for (;;) {
        const QString canonical = QFileInfo(current).canonicalFilePath();
        if (!canonical.isEmpty()) {
            rest.prepend(canonical);
            return QDir::cleanPath(rest.join(QLatin1Char('/')));
        }
        const QFileInfo info(current);
        const QString parent = info.path();
        if (parent.isEmpty() || parent == current)
            return cleanAbsolutePath;
        rest.prepend(info.fileName());
        current = parent;
    }
}

} // namespace duo::core
