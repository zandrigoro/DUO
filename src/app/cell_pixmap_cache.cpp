#include "cell_pixmap_cache.h"

#include <QAbstractItemView>
#include <QEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyle>
#include <QStyleOptionViewItem>

#include <algorithm>
#include <cmath>

namespace duo::app {

namespace {

// A plain cell: nothing in its look depends on the mouse, the selection or the focus.
bool isPlain(const QStyleOptionViewItem &option)
{
    return !(option.state & (QStyle::State_Selected | QStyle::State_MouseOver
                             | QStyle::State_HasFocus));
}

} // namespace

size_t qHash(const CellPixmapCache::Key &key, size_t seed) noexcept
{
    return qHashMulti(seed, key.row, key.column, key.id, key.width, key.height, key.state,
                      key.position, key.ratio, key.palette);
}

CellPixmapCache::CellPixmapCache(QAbstractItemView &view)
    : QObject(&view)
    , m_view(view)
{
    m_view.installEventFilter(this);
    viewResized();
}

void CellPixmapCache::viewResized()
{
    // The visible rows can be wider than the viewport (horizontal scrolling): their whole
    // width counts.
    const QSize size = m_view.viewport()->size();
    const int width = size.width() + m_view.horizontalScrollBar()->maximum();
    const qreal ratio = m_view.devicePixelRatio();
    const qreal kilobytes = 2.0 * width * size.height() * ratio * ratio * 4 / 1024;
    m_pixmaps.setMaxCost(std::max(64, static_cast<int>(kilobytes)));
}

bool CellPixmapCache::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::Hide:
    case QEvent::FontChange:
    case QEvent::StyleChange:
    case QEvent::PaletteChange:
    case QEvent::ApplicationPaletteChange:
    case QEvent::ApplicationFontChange:
    case QEvent::ThemeChange:
        m_pixmaps.clear();
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}

void CellPixmapCache::watchModel(const QAbstractItemModel *model)
{
    if (model == m_model)
        return;
    if (m_model)
        disconnect(m_model, nullptr, this, nullptr);
    m_model = model;
    m_pixmaps.clear();
    if (!model)
        return;
    // Any change of the rows or of their texts: the cells are drawn anew.
    const auto clear = [this] { m_pixmaps.clear(); };
    connect(model, &QAbstractItemModel::modelReset, this, clear);
    connect(model, &QAbstractItemModel::layoutChanged, this, clear);
    connect(model, &QAbstractItemModel::dataChanged, this, clear);
    connect(model, &QAbstractItemModel::headerDataChanged, this, clear);
    connect(model, &QAbstractItemModel::rowsInserted, this, clear);
    connect(model, &QAbstractItemModel::rowsRemoved, this, clear);
    connect(model, &QAbstractItemModel::rowsMoved, this, clear);
    connect(model, &QAbstractItemModel::columnsInserted, this, clear);
    connect(model, &QAbstractItemModel::columnsRemoved, this, clear);
    connect(model, &QAbstractItemModel::columnsMoved, this, clear);
    connect(model, &QObject::destroyed, this, [this] {
        m_model = nullptr;
        m_pixmaps.clear();
    });
}

void CellPixmapCache::paint(QPainter *painter, const QStyleOptionViewItem &option,
                            const QModelIndex &index, const std::function<void(QPainter *)> &draw)
{
    if (!isPlain(option) || option.rect.isEmpty() || !index.isValid()) {
        draw(painter);
        return;
    }
    watchModel(index.model());

    const qreal ratio = painter->device()->devicePixelRatio();
    const Key key{index.row(),
                  index.column(),
                  index.internalId(),
                  option.rect.width(),
                  option.rect.height(),
                  static_cast<int>(option.state),
                  static_cast<int>(option.viewItemPosition),
                  ratio,
                  option.palette.cacheKey()};
    if (const QPixmap *cached = m_pixmaps.object(key)) {
        painter->drawPixmap(option.rect.topLeft(), *cached);
        return;
    }

    // The cell as the view would paint it: on the viewport's background, then the cell.
    const QWidget *viewport = m_view.viewport();
    const QSize pixels(static_cast<int>(std::ceil(option.rect.width() * ratio)),
                       static_cast<int>(std::ceil(option.rect.height() * ratio)));
    auto *pixmap = new QPixmap(pixels);
    pixmap->setDevicePixelRatio(ratio);
    {
        QPainter cell(pixmap);
        cell.setRenderHints(painter->renderHints());
        cell.setFont(painter->font());
        cell.setPen(painter->pen());
        cell.translate(-option.rect.topLeft());
        // At fractional scale the rounded-up pixmap can extend one pixel past
        // the logical cell. Fill that edge too, including on the last column.
        cell.fillRect(option.rect.adjusted(0, 0, 1, 1), viewport->palette().brush(viewport->backgroundRole()));
        draw(&cell);
    }
    painter->drawPixmap(option.rect.topLeft(), *pixmap);
    const qint64 kilobytes = qint64(pixels.width()) * pixels.height() * 4 / 1024 + 1;
    m_pixmaps.insert(key, pixmap, kilobytes);
}

} // namespace duo::app
