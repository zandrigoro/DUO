#include "duo/core/folders/folder_source_registry.h"

#include "duo/core/folders/local_folder_source.h"

namespace duo::core {

FolderSourceRegistry FolderSourceRegistry::withBuiltInProviders()
{
    FolderSourceRegistry registry;
    registry.add(std::make_unique<LocalFolderSourceProvider>());
    return registry;
}

void FolderSourceRegistry::add(std::unique_ptr<FolderSourceProvider> provider)
{
    m_providers.push_back(std::move(provider));
}

std::unique_ptr<FolderSource> FolderSourceRegistry::open(const Target &target) const
{
    for (const auto &provider : m_providers) {
        if (provider->canOpen(target))
            return provider->open(target);
    }
    return nullptr;
}

} // namespace duo::core
