#pragma once

#include "duo/core/platform/volume_provider.h"

namespace duo::core::platform {

// Volumes from QStorageInfo. Same code on every OS (Qt does the OS work).
class QtVolumeProvider final : public VolumeProvider
{
public:
    QList<VolumeInfo> volumes() override;
};

} // namespace duo::core::platform
