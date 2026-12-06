#pragma once

#include <QString>
#include <QStringList>
#include <QUrl>
#include <QUuid>

#include <variant>

namespace duo::core {

// The six kinds of target (SPEC section 2). Folder, search and collection open in a pane;
// file, application and URL are external: activating them launches something and the
// pane does not change.
enum class TargetKind {
    Folder,
    Search,
    Collection,
    File,
    Application,
    Url,
};

struct FolderTarget
{
    QString path;
};

// A search: where to search and what to look for.
struct SearchTarget
{
    QString rootPath;
    QString query;
};

// A collection is identified by its id; the contents live in the database (later task).
struct CollectionTarget
{
    QUuid id;
};

struct FileTarget
{
    QString path;
};

struct ApplicationTarget
{
    QString path;
    QStringList arguments;
};

struct UrlTarget
{
    QUrl url;
};

// What a tab shows: typed data (kind + parameters), never a string with separators.
// Target has no operator==: whether two targets are "the same" is decided only by
// TargetComparer (targets/target_comparer.h).
class Target
{
public:
    using Data = std::variant<FolderTarget, SearchTarget, CollectionTarget, FileTarget,
                              ApplicationTarget, UrlTarget>;

    Target(FolderTarget value) : m_data(std::move(value)) {}
    Target(SearchTarget value) : m_data(std::move(value)) {}
    Target(CollectionTarget value) : m_data(std::move(value)) {}
    Target(FileTarget value) : m_data(std::move(value)) {}
    Target(ApplicationTarget value) : m_data(std::move(value)) {}
    Target(UrlTarget value) : m_data(std::move(value)) {}

    TargetKind kind() const;

    // True for file, application and URL: they are launched, not shown in a pane.
    bool isExternal() const;

    const Data &data() const { return m_data; }

    // The parameters if the target is of kind T, otherwise nullptr.
    template <typename T>
    const T *as() const
    {
        return std::get_if<T>(&m_data);
    }

private:
    Data m_data;
};

} // namespace duo::core
