#include "drop_target.h"

#include <QAbstractScrollArea>
#include <QDropEvent>
#include <QScrollBar>
#include <QWidget>

#include <algorithm>

#include "drop_hint.h"
#include "duo/core/platform/platform_os.h"
#include "system_drop.h"

namespace duo::app {

namespace {

// The scroll area whose viewport `surface` is, or nullptr.
QAbstractScrollArea *scrollAreaOf(QWidget *surface)
{
    auto *area = surface ? qobject_cast<QAbstractScrollArea *>(surface->parentWidget()) : nullptr;
    return area && area->viewport() == surface ? area : nullptr;
}

} // namespace

core::DropWish dropWishOf(const QDropEvent &event)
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

DropTarget::DropTarget(core::FileDrag &drag, QObject *parent)
    : QObject(parent)
    , m_drag(drag)
{
    m_springTimer.setSingleShot(true);
    m_springTimer.setInterval(kSpringMs);
    connect(&m_springTimer, &QTimer::timeout, this, [this] {
        if (m_data)
            spring(m_springKey);
    });
    m_scrollTimer.setInterval(kScrollMs);
    connect(&m_scrollTimer, &QTimer::timeout, this, &DropTarget::scrollNearEdge);
}

void DropTarget::watch(QWidget &surface)
{
    surface.setAcceptDrops(true);
    surface.installEventFilter(this);
}

core::DropEffect DropTarget::follow()
{
    if (!m_surface || !m_data)
        return core::DropEffect::None;
    const Spot spot = spotAt(*m_surface, m_position);
    const core::DropEffect effect =
        spot.folder.isEmpty() ? core::DropEffect::None : m_drag.effectAt(spot.folder, m_wish);
    const bool allowed = effect != core::DropEffect::None;

    // The spring waits as long as the mouse stays over one place, allowed or not: a tab whose
    // folder refuses the files may still have a folder for them in its list.
    if (!spot.springs) {
        m_springTimer.stop();
        m_springKey = QVariant();
    } else if (spot.mark != m_springKey) {
        m_springKey = spot.mark;
        m_springTimer.start();
    }

    // Scrolling near the edges goes on while the mouse stays there.
    if (QAbstractScrollArea *area = scrollAreaOf(m_surface)) {
        const QScrollBar *bar = area->verticalScrollBar();
        if (scrollStepsAt(m_position.y(), m_surface->height()) != 0 && bar->maximum() > bar->minimum()) {
            if (!m_scrollTimer.isActive())
                m_scrollTimer.start();
        } else {
            m_scrollTimer.stop();
        }
    }

    mark(allowed ? spot.mark : QVariant());
    const QString name = allowed ? spot.name : QString();
    // The system says it under the picture: one text is enough. Explorer may start showing its text
    // only after a few moves, so a hint that was already up goes away then.
    if (showSystemDropHint(*m_data, effect, name) || !allowed) {
        if (m_hint)
            m_hint->hide();
        return effect;
    }
    QWidget *window = m_surface->window();
    if (!m_hint)
        m_hint = new DropHint(window);
    m_hint->showAt(m_surface->mapTo(window, m_position), effect, name);
    return effect;
}

int DropTarget::scrollStepsAt(int y, int height)
{
    const int edge = std::min(kScrollEdge, height / 4);
    if (edge <= 0)
        return 0;
    // How far into the strip along the edge, 1 at its inner side to `edge` at the edge itself (and
    // beyond it): one step at the inner side, four at the edge.
    const auto steps = [edge](int depth) { return 1 + (std::clamp(depth, 1, edge) - 1) * 3 / std::max(1, edge - 1); };
    if (y < edge)
        return -steps(edge - y);
    if (y >= height - edge)
        return steps(y - (height - edge) + 1);
    return 0;
}

void DropTarget::scrollNearEdge()
{
    QAbstractScrollArea *area = scrollAreaOf(m_surface);
    const int steps = area && m_data ? scrollStepsAt(m_position.y(), m_surface->height()) : 0;
    if (steps == 0) {
        m_scrollTimer.stop();
        return;
    }
    QScrollBar *bar = area->verticalScrollBar();
    const int before = bar->value();
    bar->setValue(before + steps * bar->singleStep());
    if (bar->value() != before)
        follow(); // another item is under the mouse now
}

void DropTarget::end()
{
    m_springTimer.stop();
    m_scrollTimer.stop();
    m_springKey = QVariant();
    mark(QVariant());
    delete m_hint;
    if (m_data) // the text was for this place only
        showSystemDropHint(*m_data, core::DropEffect::None, {});
    m_data.clear();
    m_surface.clear();
}

bool DropTarget::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::DragEnter: {
        // Taken wherever the mouse comes in: without that Qt sends no moves. The move says the effect.
        auto *enter = static_cast<QDragEnterEvent *>(event);
        if (m_drag.enter(*enter->mimeData())) {
            m_data = enter->mimeData();
            m_surface = static_cast<QWidget *>(watched);
            enter->acceptProposedAction();
        } else {
            enter->ignore();
        }
        return true;
    }
    case QEvent::DragMove: {
        auto *move = static_cast<QDragMoveEvent *>(event);
        m_data = move->mimeData();
        m_surface = static_cast<QWidget *>(watched);
        m_position = move->position().toPoint();
        m_wish = dropWishOf(*move);
        const core::DropEffect effect = follow();
        if (effect == core::DropEffect::None) {
            move->ignore();
        } else {
            move->setDropAction(effect == core::DropEffect::Move ? Qt::MoveAction : Qt::CopyAction);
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
        const Spot spot = spotAt(*static_cast<QWidget *>(watched), drop->position().toPoint());
        const core::DropEffect effect =
            spot.folder.isEmpty() ? core::DropEffect::None : m_drag.effectAt(spot.folder, dropWishOf(*drop));
        end();
        if (effect == core::DropEffect::None) {
            m_drag.leave();
            drop->ignore();
            return true;
        }
        // DUO moves the files itself: "TargetMove" tells the other program not to delete them.
        drop->setDropAction(effect == core::DropEffect::Move ? Qt::TargetMoveAction : Qt::CopyAction);
        drop->accept();
        emit dropped(m_drag.drop(spot.folder, effect));
        return true;
    }
    default:
        return QObject::eventFilter(watched, event);
    }
}

} // namespace duo::app
