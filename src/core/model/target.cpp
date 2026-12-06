#include "duo/core/model/target.h"

namespace duo::core {

namespace {

template <typename... Ts>
struct Overloaded : Ts...
{
    using Ts::operator()...;
};
template <typename... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

} // namespace

TargetKind Target::kind() const
{
    return std::visit(Overloaded{
                          [](const FolderTarget &) { return TargetKind::Folder; },
                          [](const SearchTarget &) { return TargetKind::Search; },
                          [](const CollectionTarget &) { return TargetKind::Collection; },
                          [](const FileTarget &) { return TargetKind::File; },
                          [](const ApplicationTarget &) { return TargetKind::Application; },
                          [](const UrlTarget &) { return TargetKind::Url; },
                      },
                      m_data);
}

bool Target::isExternal() const
{
    switch (kind()) {
    case TargetKind::File:
    case TargetKind::Application:
    case TargetKind::Url:
        return true;
    case TargetKind::Folder:
    case TargetKind::Search:
    case TargetKind::Collection:
        return false;
    }
    return false;
}

} // namespace duo::core
