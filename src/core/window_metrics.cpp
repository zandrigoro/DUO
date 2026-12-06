#include "duo/core/window_metrics.h"

namespace duo::core {

QSize minimumWindowSize()
{
    return {780, 560};
}

QSize defaultWindowSize()
{
    return {1100, 800};
}

int minimumPaneWidth()
{
    return 380;
}

} // namespace duo::core
