#include "list_icons.h"

#include <QApplication>
#include <QStyle>

namespace duo::app {

const ListIcons &listIcons()
{
    static const ListIcons icons{QApplication::style()->standardIcon(QStyle::SP_DirIcon),
                                 QApplication::style()->standardIcon(QStyle::SP_FileIcon)};
    return icons;
}

} // namespace duo::app
