#include "pane_drop.h"

#include <QAbstractItemView>
#include <QDir>
#include <QDrag>
#include <QFileInfo>
#include <QLocale>
#include <QPainter>
#include <QPixmap>

#include <algorithm>

#include "duo/core/tabs/tab_list.h"
#include "file_list_view.h"
#include "folder_tree_view.h"
#include "icon_list_view.h"
#include "list_icons.h"
#include "segment_bar.h"
#include "tab_bar.h"

namespace duo::app {

PaneDrop::PaneDrop(core::PaneList &list, core::FileDrag &drag, FileListView &table, IconListView &icons,
                   QObject *parent)
    : DropTarget(drag, parent)
    , m_list(list)
    , m_drag(drag)
    , m_table(table)
    , m_icons(icons)
{
    watch(*table.viewport());
    watch(*icons.viewport());
}

QAbstractItemView *PaneDrop::view() const
{
    if (m_list.viewMode() == core::ViewMode::Icons)
        return &m_icons;
    return &m_table;
}

void PaneDrop::mark(const QVariant &key)
{
    const int row = key.isValid() ? key.toInt() : -1;
    const bool icons = m_list.viewMode() == core::ViewMode::Icons;
    m_icons.setDropRow(icons ? row : -1);
    m_table.setDropRow(icons ? -1 : row);
}

DropTarget::Spot PaneDrop::spotAt(QWidget &, const QPoint &position)
{
    Spot spot;
    if (m_list.status() != core::PaneList::Status::Ready || m_list.folderPath().isEmpty())
        return spot;
    const QString folder = m_list.folderPath();
    const QModelIndex index = view()->indexAt(position);
    if (index.isValid()) {
        const core::FolderItem &item = m_list.model()->itemAt(index.row());
        if (m_drag.isDragged(folder, item.name))
            return spot; // onto itself
        if (item.isFolder) {
            spot.folder = QDir(folder).filePath(item.name);
            spot.name = item.name;
            spot.mark = index.row();
            return spot;
        }
    }
    spot.folder = folder;
    return spot;
}

TabDrop::TabDrop(core::WindowLayoutState &state, core::PaneSide side, core::FileDrag &drag, TabBar &tabs,
                 QObject *parent)
    : DropTarget(drag, parent)
    , m_state(state)
    , m_side(side)
    , m_tabs(tabs)
{
    watch(tabs);
}

DropTarget::Spot TabDrop::spotAt(QWidget &, const QPoint &position)
{
    Spot spot;
    const int index = m_tabs.tabAt(position);
    const std::vector<core::Tab> &tabs = m_state.tabs(m_side);
    if (index < 0 || index >= static_cast<int>(tabs.size()))
        return spot;
    const core::Tab &tab = tabs[static_cast<std::size_t>(index)];
    spot.folder = core::tabFolderPath(tab);
    if (spot.folder.isEmpty())
        return spot; // a tab that shows no folder
    spot.name = core::tabTitle(tab);
    spot.mark = index;
    spot.springs = index != m_state.activeTabIndex(m_side);
    return spot;
}

void TabDrop::mark(const QVariant &key)
{
    m_tabs.setDropTab(key.isValid() ? key.toInt() : -1);
}

void TabDrop::spring(const QVariant &key)
{
    const int index = key.toInt();
    if (index >= 0 && index < static_cast<int>(m_state.tabs(m_side).size()))
        m_state.setActiveTabIndex(m_side, index);
}

TreeDrop::TreeDrop(core::PaneTree &tree, core::FileDrag &drag, FolderTreeView &view, QObject *parent)
    : DropTarget(drag, parent)
    , m_tree(tree)
    , m_view(view)
{
    watch(*view.viewport());
}

DropTarget::Spot TreeDrop::spotAt(QWidget &, const QPoint &position)
{
    Spot spot;
    const QModelIndex index = m_view.indexAt(position);
    if (!index.isValid() || index.data(core::FolderTreeModel::IsPlaceholderRole).toBool())
        return spot;
    spot.folder = index.data(core::FolderTreeModel::PathRole).toString();
    if (spot.folder.isEmpty())
        return spot;
    spot.name = index.data(Qt::DisplayRole).toString();
    spot.mark = spot.folder;
    const core::FolderTreeModel *model = m_tree.model();
    spot.springs = model->hasChildren(index) && !model->isExpanded(index);
    return spot;
}

void TreeDrop::mark(const QVariant &key)
{
    m_view.setDropPath(key.toString());
}

void TreeDrop::spring(const QVariant &key)
{
    core::FolderTreeModel *model = m_tree.model();
    const QModelIndex index = model->indexForPath(key.toString());
    if (index.isValid())
        model->expand(index);
}

SegmentDrop::SegmentDrop(core::PaneNavigator &navigator, core::FileDrag &drag, SegmentBar &segments,
                         QObject *parent)
    : DropTarget(drag, parent)
    , m_navigator(navigator)
    , m_segments(segments)
{
    watch(segments);
}

DropTarget::Spot SegmentDrop::spotAt(QWidget &, const QPoint &position)
{
    Spot spot;
    const int index = m_segments.segmentAt(position);
    const QList<core::AddressSegment> segments = m_navigator.segments();
    if (index < 0 || index >= segments.size())
        return spot;
    spot.folder = segments[index].path;
    spot.name = segments[index].name;
    spot.mark = index;
    return spot;
}

void SegmentDrop::mark(const QVariant &key)
{
    m_segments.setDropSegment(key.isValid() ? key.toInt() : -1);
}

QPixmap dragPicture(bool isFolder, qsizetype count, const QWidget &widget)
{
    constexpr int kIcon = 48;
    constexpr int kBadgeHeight = 20;
    QFont font = widget.font();
    font.setBold(true);
    const QString number = count > 1 ? QLocale::system().toString(count) : QString();
    const int badgeWidth =
        number.isEmpty() ? 0 : std::max(kBadgeHeight, QFontMetrics(font).horizontalAdvance(number) + 12);
    const QSize size(std::max(kIcon + badgeWidth / 2, badgeWidth), kIcon + (number.isEmpty() ? 0 : kBadgeHeight / 4));
    const qreal ratio = widget.devicePixelRatioF();
    QPixmap picture(size * ratio);
    picture.setDevicePixelRatio(ratio);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(0.85);
    (isFolder ? listIcons().folder : listIcons().file).paint(&painter, QRect(0, 0, kIcon, kIcon));
    if (!number.isEmpty()) {
        const QRect badge(size.width() - badgeWidth, size.height() - kBadgeHeight, badgeWidth, kBadgeHeight);
        painter.setOpacity(1);
        painter.setPen(Qt::NoPen);
        painter.setBrush(widget.palette().color(QPalette::Highlight));
        painter.drawRoundedRect(badge, kBadgeHeight / 2.0, kBadgeHeight / 2.0);
        painter.setPen(widget.palette().color(QPalette::HighlightedText));
        painter.setFont(font);
        painter.drawText(badge, Qt::AlignCenter, number);
    }
    return picture;
}

void dragFiles(QWidget &source, const core::platform::ClipboardFiles &files, bool seizedFolder)
{
    if (files.isEmpty())
        return;
    auto *drag = new QDrag(&source); // Qt deletes it
    drag->setMimeData(core::platform::makeDraggedFiles(files).release());
    const QPixmap picture = dragPicture(seizedFolder, files.paths.size(), source);
    drag->setPixmap(picture);
    const QSizeF size = picture.deviceIndependentSize();
    drag->setHotSpot(QPoint(qRound(size.width() / 2), qRound(size.height()) + 2)); // over the mouse
    drag->exec(Qt::CopyAction | Qt::MoveAction, Qt::CopyAction);
}

} // namespace duo::app
