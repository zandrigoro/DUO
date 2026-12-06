#include "duo/core/list/list_settings.h"

namespace duo::core {

void ListSettings::setShowHidden(bool show)
{
    if (m_showHidden == show)
        return;
    m_showHidden = show;
    emit showHiddenChanged(show);
}

} // namespace duo::core
