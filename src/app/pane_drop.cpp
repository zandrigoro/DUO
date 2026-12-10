#include "pane_drop.h"

#include <QAbstractItemView>
#include <QDir>
#include <QDropEvent>
#include <QFileInfo>
#include <QLocale>
#include <QPainter>
#include <QPixmap>

#include <algorithm>

#include "drop_hint.h"
#include "duo/core/platform/platform_os.h"
#include "file_list_view.h"
#include "icon_list_view.h"
#include "list_icons.h"
#include "system_drop.h"

namespace duo::app {

namespace {

core::DropWish wishOf(const QDropEvent &event)
{
    const Qt::KeyboardModifiers keys = event.modifiers();
    const Qt::DropActions offered = event.possibleActions();
    core::DropWish wish;
    if (core::platform::currentOs() == core::platform::PlatformOs::MacOS) {
        // As in Finder: Option copies, Command (Qt's "Control") moves. The system offers only that one then.
        wish.forceCopy = keys & Qt::AltModifier;
        wish.forceMove = keys & (Qt::ControlModifier | Qt::ShiftModifier);
    } else {
        wish.forceCopy = keys & Qt::ControlModifier;
        wish.forceMove = keys & Qt::ShiftModifier;
    }
    wish.mayCopy = offered & Qt::CopyAction;
    wish.mayMove = offered & Qt::MoveAction;
    return wish;
}

} // namespace

PaneDrop::PaneDrop(core::PaneList &list, core::FileDrag &drag, FileListView &table, IconListView &icons,
                   QObject *parent)
    : QObject(parent)
    , m_list(list)
    , m_drag(drag)
    , m_table(table)
    , m_icons(icons)
{
    for (QAbstractItemView *each : {static_cast<QAbstractItemView *>(&table),
                                    static_cast<QAbstractItemView *>(&icons)}) {
        each->viewport()->setAcceptDrops(true);
        each->viewport()->installEventFilter(this);
    }
}

QAbstractItemView *PaneDrop::view() const
{
    if (m_list.viewMode() == core::ViewMode::Icons)
        return &m_icons;
    return &m_table;
}

void PaneDrop::setDropRow(int row)
{
    const bool icons = m_list.viewMode() == core::ViewMode::Icons;
    m_icons.setDropRow(icons ? row : -1);
    m_table.setDropRow(icons ? -1 : row);
}

PaneDrop::Place PaneDrop::placeFor(const QDropEvent &event)
{
    Place place;
    if (m_list.status() != core::PaneList::Status::Ready || m_list.folderPath().isEmpty())
        return place;
    place.folder = m_list.folderPath();
    const QModelIndex index = view()->indexAt(event.position().toPoint());
    if (index.isValid()) {
        const core::FolderItem &item = m_list.model()->itemAt(index.row());
        if (m_drag.isDragged(place.folder, item.name))
            return place; // onto itself
        if (item.isFolder) {
            place.folder = QDir(place.folder).filePath(item.name);
            place.row = index.row();
        }
    }
    place.effect = m_drag.effectAt(place.folder, wishOf(event));
    return place;
}

void PaneDrop::show(const QDropEvent &event, const Place &place)
{
    const bool allowed = place.effect != core::DropEffect::None;
    setDropRow(allowed ? place.row : -1);
    const QString name = allowed && place.row >= 0 ? QFileInfo(place.folder).fileName() : QString();
    // The system says it under the picture: one text is enough. Explorer may start showing its text
    // only after a few moves, so a hint that was already up goes away then.
    if (showSystemDropHint(*event.mimeData(), place.effect, name) || !allowed) {
        if (m_hint)
            m_hint->hide();
        return;
    }
    if (!m_hint)
        m_hint = new DropHint(view()->window());
    m_hint->showAt(view()->viewport()->mapTo(view()->window(), event.position().toPoint()), place.effect, name);
}

void PaneDrop::end()
{
    setDropRow(-1);
    delete m_hint;
    if (m_data) // the text was for this list only
        showSystemDropHint(*m_data, core::DropEffect::None, {});
    m_data.clear();
}

bool PaneDrop::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::DragEnter: {
        // Taken wherever the mouse comes in: without that Qt sends no moves. The move says the effect.
        auto *enter = static_cast<QDragEnterEvent *>(event);
        if (m_drag.enter(*enter->mimeData())) {
            m_data = enter->mimeData();
            enter->acceptProposedAction();
        } else {
            enter->ignore();
        }
        return true;
    }
    case QEvent::DragMove: {
        auto *move = static_cast<QDragMoveEvent *>(event);
        const Place place = placeFor(*move);
        show(*move, place);
        if (place.effect == core::DropEffect::None) {
            move->ignore();
        } else {
            move->setDropAction(place.effect == core::DropEffect::Move ? Qt::MoveAction : Qt::CopyAction);
            move->accept();
        }
        return true;
    }
    case QEvent::DragLeave: // also after Esc
        end();
        m_drag.leave();
        return true;
    case QEvent::Drop: {
        auto *drop = static_cast<QDropEvent *>(event);
        const Place place = placeFor(*drop);
        end();
        if (place.effect == core::DropEffect::None) {
            m_drag.leave();
            drop->ignore();
            return true;
        }
        // DUO moves the files itself: "TargetMove" tells the other program not to delete them.
        drop->setDropAction(place.effect == core::DropEffect::Move ? Qt::TargetMoveAction : Qt::CopyAction);
        drop->accept();
        emit dropped(m_drag.drop(place.folder, place.effect));
        return true;
    }
    default:
        return QObject::eventFilter(watched, event);
    }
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

} // namespace duo::app
