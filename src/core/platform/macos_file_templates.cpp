#include "duo/core/platform/file_templates.h"

namespace duo::core::platform {

// macOS has no templates for new files: they are made empty.
std::unique_ptr<FileTemplates> createFileTemplates()
{
    return createFolderTemplates({});
}

} // namespace duo::core::platform
