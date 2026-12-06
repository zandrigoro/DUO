#pragma once

#include "duo/core/folders/folder_source.h"

#include <memory>
#include <vector>

namespace duo::core {

// The extension point for source kinds: providers are asked in the order they were added.
class FolderSourceRegistry
{
public:
    // A registry with the built-in providers (local folders).
    static FolderSourceRegistry withBuiltInProviders();

    void add(std::unique_ptr<FolderSourceProvider> provider);

    // nullptr when no provider can open the target (for example an external target).
    std::unique_ptr<FolderSource> open(const Target &target) const;

private:
    std::vector<std::unique_ptr<FolderSourceProvider>> m_providers;
};

} // namespace duo::core
