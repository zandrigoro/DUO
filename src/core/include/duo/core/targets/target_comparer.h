#pragma once

#include "duo/core/model/target.h"

#include <QString>

#include <functional>

namespace duo::core {

// The single place in Core that decides whether two targets (or two paths) are the same.
//
// Paths are compared after: Unicode NFC; "." and ".." resolved and separators unified
// (QDir::cleanPath, pure string work); trailing separators removed (except on a root).
// Case sensitivity comes from a rule per path (default: the OS rule from the Platform layer:
// insensitive on Windows and macOS, sensitive on Linux).
//
// LinkMode::Keep never touches the disk. LinkMode::Resolve also follows symbolic links
// (and junctions) in every segment, so a link equals its target; it reads the disk, and a
// link loop is compared as written.
//
// Search: root path + query (exact, NFC). Collection: id. Application: path + arguments
// (exact list). URL: canonical QUrl form (scheme and host case ignored, path case kept).
class TargetComparer
{
public:
    using CaseRule = std::function<Qt::CaseSensitivity(const QString &normalizedPath)>;

    enum class LinkMode {
        Keep,
        Resolve,
    };

    TargetComparer(CaseRule caseRule, LinkMode linkMode);

    // OS case rule, links kept, no disk access. Use this in hot paths.
    static const TargetComparer &standard();
    // OS case rule, links resolved (reads the disk).
    static const TargetComparer &resolvingLinks();

    bool equals(const Target &a, const Target &b) const;
    bool pathsEqual(const QString &a, const QString &b) const;

    // When `path` is inside `ancestor` (at any depth): the name of the first folder below
    // `ancestor` on the way to `path` ("/a" and "/a/b/c" give "b"). Otherwise empty.
    QString firstSegmentBelow(const QString &ancestor, const QString &path) const;

    // `path` is `ancestor` or inside it (at any depth).
    bool isAtOrInside(const QString &ancestor, const QString &path) const;
    // What `path` is called after the folder `from` was renamed to `to`: the new path when it is
    // `from` or inside it, otherwise empty. The rest of the path keeps its spelling.
    QString renamedPath(const QString &path, const QString &from, const QString &to) const;

    // The form paths are compared in (case not folded).
    QString normalizedPath(const QString &path) const;
    // A key for `path` that is equal for two paths exactly when pathsEqual() says so: the
    // normalized path, case folded where the case rule ignores case (for lists that must not
    // hold the same place twice).
    QString pathKey(const QString &path) const;

private:
    QString resolveLinks(const QString &cleanAbsolutePath) const;

    CaseRule m_caseRule;
    LinkMode m_linkMode;
};

} // namespace duo::core
