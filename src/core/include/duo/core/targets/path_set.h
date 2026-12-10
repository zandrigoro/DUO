#pragma once

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

namespace duo::core {

// Many objects, usually of one folder (100,000 files of a Delete, task 028): whether a path meets
// them is answered by folder, never object by object. Paths are compared as TargetComparer does;
// the disk is not touched.
class PathSet
{
public:
    PathSet() = default;
    // `folder`: what stands for the folder of some objects here (asked once for each folder).
    PathSet(const QStringList &paths, const std::function<QString(const QString &)> &folder = {});

    // Objects that are all in the folder `folder`, written without a slash at the end: shares the
    // list and looks at none of them.
    static PathSet ofFolder(const QString &folder, const QStringList &paths);

    void add(const PathSet &other);
    bool isEmpty() const { return m_folders.isEmpty(); }

    // An object of the set is `path` or a folder above it.
    bool holds(const QString &path) const;
    // holds(), or one of them is inside `path`.
    bool touches(const QString &path) const;
    // An object of one set is an object of the other or above or inside one.
    bool touches(const PathSet &other) const;
    // The same objects, in any order. Two Unicode forms of a name are two objects here.
    bool sameAs(const PathSet &other) const;

    bool operator==(const PathSet &other) const;

private:
    struct Folder
    {
        QStringList paths; // as they were given: no new string for each of them
        mutable QSet<QString> keys = {}; // of their names, made when first needed

        const QSet<QString> &nameKeys(const QString &folder) const;
    };

    bool holdsKey(QString key) const;

    QHash<QString, Folder> m_folders; // by the key of the folder; a root is in the folder ""
};

} // namespace duo::core
