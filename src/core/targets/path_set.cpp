#include "duo/core/targets/path_set.h"

#include "duo/core/platform/path_case.h"
#include "duo/core/targets/target_comparer.h"

#include <QDir>

#include <algorithm>

namespace duo::core {

namespace {

QString keyOf(const QString &path)
{
    return TargetComparer::standard().pathKey(path);
}

// "C:/a/b" is "b" in "C:/a"; "C:/a" is "a" in "C:/"; "C:/" is itself in "".
qsizetype folderLength(const QString &path)
{
    if (path.endsWith(QLatin1Char('/')))
        return 0;
    const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
    if (slash < 0)
        return 0;
    // Only "C:/" itself: on Linux and macOS a folder may be called "Notes:".
    const bool root = slash == 0 || (slash == 2 && path.at(1) == QLatin1Char(':'));
    return root ? slash + 1 : slash;
}

QStringView nameAfter(const QString &path, qsizetype folder)
{
    const bool slash = folder > 0 && path.at(folder - 1) != QLatin1Char('/');
    return QStringView(path).mid(slash ? folder + 1 : folder);
}

QStringView nameOf(const QString &path)
{
    return nameAfter(path, folderLength(path));
}

bool isPlain(const QString &path)
{
    return !path.endsWith(QLatin1Char('/')) && !path.endsWith(QLatin1String("/."))
           && !path.endsWith(QLatin1String("/.."));
}

} // namespace

PathSet::PathSet(const QStringList &paths, const std::function<QString(const QString &)> &folder)
{
    // All of one folder, as another program usually gives them (task 031): the list is shared.
    if (!paths.isEmpty() && isPlain(paths.first())) {
        const qsizetype length = folderLength(paths.first());
        const QStringView first = QStringView(paths.first()).left(length);
        const bool oneFolder = std::all_of(paths.cbegin(), paths.cend(), [&](const QString &path) {
            return isPlain(path) && folderLength(path) == length && QStringView(path).left(length) == first;
        });
        if (oneFolder) {
            const QString last = first.toString();
            m_folders[last.isEmpty() ? last : keyOf(folder ? folder(last) : last)].paths = paths;
            return;
        }
    }
    QHash<QString, QString> keys; // by the folder as it is written
    QString last;
    Folder *into = nullptr;
    for (const QString &written : paths) {
        const QString path = isPlain(written) ? written : QDir::cleanPath(written);
        const qsizetype length = folderLength(path);
        if (!into || QStringView(path).left(length) != last) {
            last = path.left(length);
            auto key = keys.constFind(last);
            if (key == keys.constEnd())
                key = keys.insert(last, last.isEmpty() ? last : keyOf(folder ? folder(last) : last));
            into = &m_folders[*key];
        }
        into->paths.append(path);
    }
}

PathSet PathSet::ofFolder(const QString &folder, const QStringList &paths)
{
    PathSet set;
    if (!paths.isEmpty())
        set.m_folders[keyOf(folder)].paths = paths;
    return set;
}

void PathSet::add(const PathSet &other)
{
    for (auto it = other.m_folders.cbegin(); it != other.m_folders.cend(); ++it) {
        Folder &into = m_folders[it.key()];
        if (into.paths.isEmpty()) {
            into = *it;
            continue;
        }
        into.paths.append(it->paths);
        into.keys.clear();
    }
}

const QSet<QString> &PathSet::Folder::nameKeys(const QString &folder) const
{
    if (keys.isEmpty()) {
        const bool ignoresCase = platform::defaultPathCaseSensitivity(folder) == Qt::CaseInsensitive;
        keys.reserve(paths.size());
        for (const QString &path : paths) {
            const QString composed = nameOf(path).toString().normalized(QString::NormalizationForm_C);
            keys.insert(ignoresCase ? composed.toCaseFolded() : composed);
        }
    }
    return keys;
}

bool PathSet::holdsKey(QString key) const
{
    while (!key.isEmpty()) {
        const qsizetype length = folderLength(key);
        const QString folder = key.left(length);
        const auto it = m_folders.constFind(folder);
        if (it != m_folders.constEnd() && it->nameKeys(folder).contains(nameAfter(key, length).toString()))
            return true;
        key = folder;
    }
    return false;
}

bool PathSet::holds(const QString &path) const
{
    return !isEmpty() && holdsKey(keyOf(path));
}

bool PathSet::touches(const QString &path) const
{
    if (isEmpty())
        return false;
    const QString key = keyOf(path);
    const QString inside = key.endsWith(QLatin1Char('/')) ? key : key + QLatin1Char('/');
    const bool around = std::any_of(m_folders.keyBegin(), m_folders.keyEnd(), [&](const QString &folder) {
        return folder == key || folder.startsWith(inside);
    });
    return around || holdsKey(key);
}

bool PathSet::touches(const PathSet &other) const
{
    const auto folderIn = [](const PathSet &a, const PathSet &b) {
        return std::any_of(a.m_folders.keyBegin(), a.m_folders.keyEnd(),
                           [&b](const QString &folder) { return b.holdsKey(folder); });
    };
    if (folderIn(*this, other) || folderIn(other, *this))
        return true;
    for (auto it = m_folders.cbegin(); it != m_folders.cend(); ++it) {
        const auto theirs = other.m_folders.constFind(it.key());
        if (theirs != other.m_folders.constEnd() && it->nameKeys(it.key()).intersects(theirs->nameKeys(it.key())))
            return true;
    }
    return false;
}

bool PathSet::sameAs(const PathSet &other) const
{
    if (*this == other)
        return true;
    if (m_folders.size() != other.m_folders.size())
        return false;
    for (auto it = m_folders.cbegin(); it != m_folders.cend(); ++it) {
        const auto theirs = other.m_folders.constFind(it.key());
        if (theirs == other.m_folders.constEnd() || theirs->paths.size() != it->paths.size())
            return false;
        const bool ignoresCase = platform::defaultPathCaseSensitivity(it.key()) == Qt::CaseInsensitive;
        const auto sorted = [ignoresCase](const QStringList &paths) {
            QStringList names;
            names.reserve(paths.size());
            for (const QString &path : paths)
                names << (ignoresCase ? nameOf(path).toString().toCaseFolded() : nameOf(path).toString());
            names.sort();
            return names;
        };
        if (sorted(it->paths) != sorted(theirs->paths))
            return false;
    }
    return true;
}

bool PathSet::operator==(const PathSet &other) const
{
    return m_folders.size() == other.m_folders.size()
           && std::all_of(m_folders.keyValueBegin(), m_folders.keyValueEnd(), [&other](const auto &entry) {
                  const auto theirs = other.m_folders.constFind(entry.first);
                  return theirs != other.m_folders.constEnd()
                         && std::equal(theirs->paths.cbegin(), theirs->paths.cend(), entry.second.paths.cbegin(),
                                       entry.second.paths.cend(),
                                       [](const QString &a, const QString &b) { return nameOf(a) == nameOf(b); });
              });
}

} // namespace duo::core
