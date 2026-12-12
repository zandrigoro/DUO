#include "filter_popup.h"

#include "filter_texts.h"
#include "search_row.h"

#include "duo/core/list/pane_list.h"

#include <QApplication>
#include <QCalendarWidget>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QSignalBlocker>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>

namespace duo::app {

namespace {

constexpr int kMenuWidth = 250;     // logical pixels, as the mockup
constexpr int kOptionsWidth = 262;
constexpr int kGap = 2;             // between the menu and the options
constexpr int kListMaxHeight = 170; // the check boxes of a list
constexpr int kFindFrom = 8;        // more entries than this: "Find in the list"
constexpr int kCountRole = CheckListModel::CountRole;
const QDate kNoDate(1900, 1, 1); // a date field shows nothing on it

// The Windows 11 style uses a font glyph that can be missing. Keep the native
// frame and label, but use the same painted triangle as DropArrowButton.
class SizeUnitBox final : public QComboBox
{
public:
    using QComboBox::QComboBox;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QStylePainter painter(this);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        const QRect arrow = style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxArrow, this);
        option.subControls.setFlag(QStyle::SC_ComboBoxArrow, false);
        painter.drawComplexControl(QStyle::CC_ComboBox, option);
        painter.drawControl(QStyle::CE_ComboBoxLabel, option);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(option.palette.buttonText());
        painter.translate(QRectF(arrow).center());
        painter.drawPolygon(QPolygonF{QPointF(-3, -1), QPointF(3, -1), QPointF(0, 3)});
    }
};

QColor mixed(const QColor &a, const QColor &b, qreal amount)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * amount, a.greenF() + (b.greenF() - a.greenF()) * amount,
                            a.blueF() + (b.blueF() - a.blueF()) * amount);
}

// The value colour of the menu (the accent, lighter on a dark background).
QColor valueColor(const QPalette &palette)
{
    const QColor accent = palette.color(QPalette::Accent);
    return palette.color(QPalette::Window).lightness() < 128 ? mixed(accent, Qt::white, 0.55) : accent.darker(115);
}

QColor dimColor(const QPalette &palette)
{
    QColor dim = palette.color(QPalette::Text);
    dim.setAlphaF(0.55f);
    return dim;
}

// The check boxes of a List: the box (DUO's tick), the label and the count in grey after it.
class CheckListDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem cell = option;
        initStyleOption(&cell, index);
        const QString text = cell.text;
        cell.text.clear();
        cell.features &= ~QStyleOptionViewItem::HasCheckIndicator;
        const QWidget *widget = option.widget;
        QStyle *style = widget ? widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &cell, painter, widget);

        const int side = cell.fontMetrics.height() - 2;
        const QRect box(cell.rect.left() + 2, cell.rect.center().y() - side / 2, side, side);
        paintTickBox(*painter, box, cell.palette, index.data(Qt::CheckStateRole).toInt() == Qt::Checked);
        QRect area = cell.rect.adjusted(box.right() + 7 - cell.rect.left(), 0, -2, 0);
        const QString count = index.data(kCountRole).toString();
        const int countWidth = cell.fontMetrics.horizontalAdvance(count) + 6;
        const QString shown = cell.fontMetrics.elidedText(text, Qt::ElideRight, std::max(0, area.width() - countWidth));
        painter->save();
        painter->setFont(cell.font);
        painter->setPen(cell.palette.color(QPalette::Text));
        painter->drawText(area, Qt::AlignLeft | Qt::AlignVCenter, shown);
        area.setLeft(area.left() + cell.fontMetrics.horizontalAdvance(shown) + 6);
        painter->setPen(dimColor(cell.palette));
        painter->drawText(area, Qt::AlignLeft | Qt::AlignVCenter, count);
        painter->restore();
    }
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QSize size = QStyledItemDelegate::sizeHint(option, index);
        size.setHeight(option.fontMetrics.height() + 4);
        return size;
    }
};

// A text button in the accent colour (all, none, Clear).
class LinkButton : public QToolButton
{
public:
    explicit LinkButton(const QString &text, QWidget *parent)
        : QToolButton(parent)
    {
        setText(text);
        setAutoRaise(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        QPalette colors = palette();
        colors.setColor(QPalette::ButtonText, valueColor(colors));
        setPalette(colors);
    }
};

// The options' box: the background and frame are painted by FilterPopup.
class OptionsBox : public QWidget
{
public:
    using QWidget::QWidget;
};

} // namespace

void paintCross(QPainter &painter, const QRectF &box, const QColor &color)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(color, 1.3, Qt::SolidLine, Qt::RoundCap));
    const qreal r = std::min(box.width(), box.height()) / 2 - 0.5;
    const QPointF c = box.center();
    painter.drawLine(QPointF(c.x() - r, c.y() - r), QPointF(c.x() + r, c.y() + r));
    painter.drawLine(QPointF(c.x() - r, c.y() + r), QPointF(c.x() + r, c.y() - r));
    painter.restore();
}

void paintChevron(QPainter &painter, const QRectF &box, const QColor &color, bool left)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(color, 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const qreal h = std::min(box.width(), box.height()) / 2 - 0.5;
    const QPointF c = box.center();
    const qreal d = left ? h / 2 : -h / 2;
    QPainterPath path;
    path.moveTo(c.x() + d, c.y() - h);
    path.lineTo(c.x() - d, c.y());
    path.lineTo(c.x() + d, c.y() + h);
    painter.drawPath(path);
    painter.restore();
}

// --- FiltersButton.

FiltersButton::FiltersButton(QWidget *parent)
    : QToolButton(parent)
{
    setObjectName(QStringLiteral("filtersButton"));
    setFocusPolicy(Qt::TabFocus);
    setCount(0);
}

void FiltersButton::setCount(int count)
{
    setText(FilterTexts::button(count));
    setAccessibleName(text());
    updateGeometry();
}

QSize FiltersButton::sizeHint() const
{
    const QFontMetrics metrics(font());
    return {metrics.horizontalAdvance(text()) + 32, std::max(QToolButton::sizeHint().height(), metrics.height() + 8)};
}

void FiltersButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    QStyleOptionToolButton option;
    initStyleOption(&option);
    option.text.clear();
    style()->drawComplexControl(QStyle::CC_ToolButton, &option, &painter, this);
    const QColor color = palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::ButtonText);
    painter.setPen(color);
    painter.drawText(rect().adjusted(9, 0, -20, 0), Qt::AlignLeft | Qt::AlignVCenter, text());
    // The ▾.
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    const QPointF c(width() - 13, height() / 2.0 + 1);
    const QPointF points[] = {{c.x() - 4, c.y() - 2}, {c.x() + 4, c.y() - 2}, {c.x(), c.y() + 2.5}};
    painter.drawPolygon(points, 3);
}

// --- FilterMenuList.

FilterMenuList::FilterMenuList(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("filterMenu"));
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_TranslucentBackground);
}

void FilterMenuList::setRows(std::vector<Row> rows)
{
    const std::optional<core::FileListColumn> current =
        m_current >= 0 && m_current < static_cast<int>(m_rows.size()) ? m_rows[static_cast<std::size_t>(m_current)].column
                                                                       : std::nullopt;
    m_rows = std::move(rows);
    if (m_current >= static_cast<int>(m_rows.size()))
        m_current = static_cast<int>(m_rows.size()) - 1;
    if (current && rowOf(*current) >= 0)
        m_current = rowOf(*current);
    updateGeometry();
    update();
}

void FilterMenuList::setCurrentRow(int row)
{
    if (row < -1 || row >= static_cast<int>(m_rows.size()) || row == m_current)
        return;
    m_current = row;
    update();
}

int FilterMenuList::rowOf(core::FileListColumn column) const
{
    for (std::size_t i = 0; i < m_rows.size(); ++i) {
        if (m_rows[i].column == column)
            return static_cast<int>(i);
    }
    return -1;
}

int FilterMenuList::rowHeight() const
{
    return fontMetrics().height() + 10;
}

QRect FilterMenuList::rowRect(int row) const
{
    if (row < 0 || row >= static_cast<int>(m_rows.size()))
        return {};
    int top = 4 + row * rowHeight();
    if (!m_rows[static_cast<std::size_t>(row)].column)
        top += 9; // the line above "Clear all filters"
    return {0, top, width(), rowHeight()};
}

QRect FilterMenuList::crossRect(int row) const
{
    const QRect line = rowRect(row);
    if (line.isEmpty() || !m_rows[static_cast<std::size_t>(row)].column || m_rows[static_cast<std::size_t>(row)].value.isEmpty())
        return {};
    return {line.right() - 10 - 16 - 18, line.top(), 18, line.height()};
}

QSize FilterMenuList::sizeHint() const
{
    int height = 8 + static_cast<int>(m_rows.size()) * rowHeight();
    if (!m_rows.empty() && !m_rows.back().column)
        height += 9;
    return {kMenuWidth, height};
}

int FilterMenuList::rowAt(const QPoint &point) const
{
    for (int row = 0; row < static_cast<int>(m_rows.size()); ++row) {
        if (rowRect(row).contains(point))
            return row;
    }
    return -1;
}

void FilterMenuList::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const QPalette colors = palette();
    const QColor text = colors.color(QPalette::Text);
    const QColor dim = dimColor(colors);
    const QColor value = valueColor(colors);
    const QFontMetrics metrics = fontMetrics();
    for (int row = 0; row < static_cast<int>(m_rows.size()); ++row) {
        const Row &item = m_rows[static_cast<std::size_t>(row)];
        const QRect line = rowRect(row);
        if (!item.column) {
            QColor rule = text;
            rule.setAlphaF(0.18f);
            painter.fillRect(QRect(0, line.top() - 5, width(), 1), rule);
        }
        if (row == m_current) {
            QColor hover = text;
            hover.setAlphaF(hasFocus() ? 0.14f : 0.09f);
            painter.fillRect(line, hover);
        }
        const QRect content = line.adjusted(12, 0, -10, 0);
        painter.setPen(text);
        if (!item.column) {
            painter.drawText(content, Qt::AlignLeft | Qt::AlignVCenter, item.name);
            continue;
        }
        const int nameWidth = metrics.horizontalAdvance(item.name);
        painter.drawText(content, Qt::AlignLeft | Qt::AlignVCenter, item.name);
        // ›, then ✕ when set, then the value.
        paintChevron(painter, QRectF(content.right() - 10, line.center().y() - 4.5, 9, 9), dim);
        int right = content.right() - 18;
        const QRect cross = crossRect(row);
        if (!cross.isEmpty()) {
            paintCross(painter, QRectF(cross.center().x() - 3.5, cross.center().y() - 3.5, 7, 7), value);
            right = cross.left() - 2;
        }
        const QRect valueArea(content.left() + nameWidth + 10, line.top(), std::max(0, right - content.left() - nameWidth - 10),
                              line.height());
        QFont small = font();
        if (small.pointSizeF() > 0)
            small.setPointSizeF(small.pointSizeF() * 0.92);
        painter.setFont(small);
        const QFontMetrics smallMetrics(small);
        if (!item.value.isEmpty()) {
            painter.setPen(value);
            painter.drawText(valueArea, Qt::AlignRight | Qt::AlignVCenter,
                             smallMetrics.elidedText(item.value, Qt::ElideRight, valueArea.width()));
        } else if (item.notShown) {
            painter.setPen(dim);
            painter.drawText(valueArea, Qt::AlignRight | Qt::AlignVCenter,
                             smallMetrics.elidedText(FilterTexts::notShown(), Qt::ElideRight, valueArea.width()));
        }
        painter.setFont(font());
    }
}

void FilterMenuList::keyPressEvent(QKeyEvent *event)
{
    const int count = static_cast<int>(m_rows.size());
    switch (event->key()) {
    case Qt::Key_Up:
        if (count > 0) {
            setCurrentRow(m_current <= 0 ? count - 1 : m_current - 1);
            emit currentChanged(m_current);
        }
        return;
    case Qt::Key_Down:
        if (count > 0) {
            setCurrentRow(m_current < 0 || m_current >= count - 1 ? 0 : m_current + 1);
            emit currentChanged(m_current);
        }
        return;
    case Qt::Key_Right:
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        if (m_current >= 0 && m_current < count) {
            if (m_rows[static_cast<std::size_t>(m_current)].column)
                emit openRequested(m_current);
            else if (event->key() != Qt::Key_Right)
                emit clearAllRequested();
        }
        return;
    case Qt::Key_Delete:
        if (m_current >= 0 && m_current < count && m_rows[static_cast<std::size_t>(m_current)].column
            && !m_rows[static_cast<std::size_t>(m_current)].value.isEmpty())
            emit removeRequested(*m_rows[static_cast<std::size_t>(m_current)].column);
        return;
    case Qt::Key_Escape:
        emit closeRequested();
        return;
    default:
        QWidget::keyPressEvent(event);
    }
}

void FilterMenuList::mouseMoveEvent(QMouseEvent *event)
{
    const int row = rowAt(event->position().toPoint());
    if (row >= 0 && row != m_current) {
        setCurrentRow(row);
        emit currentChanged(row);
    }
}

void FilterMenuList::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;
    const QPoint point = event->position().toPoint();
    const int row = rowAt(point);
    if (row < 0)
        return;
    setCurrentRow(row);
    const Row &item = m_rows[static_cast<std::size_t>(row)];
    if (!item.column) {
        emit clearAllRequested();
        return;
    }
    if (crossRect(row).contains(point)) {
        emit removeRequested(*item.column);
        return;
    }
    emit openRequested(row);
}

// --- FilterPopup.

void CheckListModel::setEntries(std::vector<Entry> entries)
{
    bool same = entries.size() == m_entries.size();
    for (std::size_t i = 0; same && i < entries.size(); ++i)
        same = entries[i].key == m_entries[i].key && entries[i].label == m_entries[i].label;
    if (!same) {
        beginResetModel();
        m_entries = std::move(entries);
        filterRows();
        endResetModel();
        return;
    }
    bool changed = false;
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].ticked != m_entries[i].ticked || entries[i].count != m_entries[i].count) {
            m_entries[i] = std::move(entries[i]);
            changed = true;
        }
    }
    if (changed && !m_rows.empty())
        emit dataChanged(index(0), index(rowCount() - 1)); // one signal, not one per row
}

void CheckListModel::setFind(const QString &text)
{
    if (text == m_find)
        return;
    beginResetModel();
    m_find = text;
    filterRows();
    endResetModel();
}

void CheckListModel::filterRows()
{
    m_rows.clear();
    m_rows.reserve(m_entries.size());
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        if (m_find.isEmpty() || m_entries[i].label.contains(m_find, Qt::CaseInsensitive))
            m_rows.push_back(static_cast<int>(i));
    }
}

int CheckListModel::rowOfKey(const QString &key) const
{
    for (std::size_t row = 0; row < m_rows.size(); ++row) {
        if (m_entries[static_cast<std::size_t>(m_rows[row])].key == key)
            return static_cast<int>(row);
    }
    return -1;
}

void CheckListModel::toggle(int row)
{
    if (row < 0 || row >= rowCount())
        return;
    Entry &entry = m_entries[static_cast<std::size_t>(m_rows[static_cast<std::size_t>(row)])];
    entry.ticked = !entry.ticked;
    emit dataChanged(index(row), index(row), {Qt::CheckStateRole});
}

void CheckListModel::tickShown()
{
    for (const int entry : m_rows)
        m_entries[static_cast<std::size_t>(entry)].ticked = true;
    if (!m_rows.empty())
        emit dataChanged(index(0), index(rowCount() - 1), {Qt::CheckStateRole});
}

QSet<QString> CheckListModel::tickedKeys() const
{
    QSet<QString> keys;
    for (const Entry &entry : m_entries) {
        if (entry.ticked)
            keys.insert(entry.key);
    }
    return keys;
}

int CheckListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

QVariant CheckListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount())
        return {};
    const Entry &entry = m_entries[static_cast<std::size_t>(m_rows[static_cast<std::size_t>(index.row())])];
    switch (role) {
    case Qt::DisplayRole:
    case Qt::ToolTipRole:
        return entry.label;
    case Qt::CheckStateRole:
        return entry.ticked ? Qt::Checked : Qt::Unchecked;
    case KeyRole:
        return entry.key;
    case CountRole:
        return entry.count;
    default:
        return {};
    }
}

FilterPopup::FilterPopup(core::PaneList &list, QWidget *parent)
    : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
    , m_list(list)
{
    setObjectName(QStringLiteral("filterPopup"));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DeleteOnClose);
    m_menu = new FilterMenuList(this);
    connect(m_menu, &FilterMenuList::currentChanged, this, [this](int row) {
        if (row >= 0 && m_menu->rows()[static_cast<std::size_t>(row)].column)
            openOptions(row, false);
        else
            closeOptions();
    });
    connect(m_menu, &FilterMenuList::openRequested, this, [this](int row) { openOptions(row, true); });
    connect(m_menu, &FilterMenuList::removeRequested, this,
            [this](core::FileListColumn column) { m_list.setColumnFilter(column, {}); });
    connect(m_menu, &FilterMenuList::clearAllRequested, this, [this] { m_list.clearColumnFilters(); });
    connect(m_menu, &FilterMenuList::closeRequested, this, &QWidget::close);
    // A filter change sends both signals one after the other: one refresh for the two. The
    // status alone changes while a search runs (new results, new counts).
    connect(&m_list, &core::PaneList::searchChanged, this, [this] {
        refresh();
        if (!m_refreshedNow) {
            m_refreshedNow = true;
            QTimer::singleShot(0, this, [this] { m_refreshedNow = false; });
        }
    });
    connect(&m_list, &core::PaneList::statusChanged, this, [this] {
        if (!m_refreshedNow)
            refresh();
    });
}

FilterPopup::~FilterPopup() = default;

void FilterPopup::popup(const QPoint &globalTopLeft, std::optional<core::FileListColumn> column)
{
    m_menuTopLeft = globalTopLeft;
    refreshMenu();
    m_menu->setCurrentRow(column ? m_menu->rowOf(*column) : 0);
    place();
    show();
    m_menu->setFocus(Qt::PopupFocusReason);
    if (column && m_menu->rowOf(*column) >= 0)
        openOptions(m_menu->rowOf(*column), true);
}

QWidget *FilterPopup::options() const
{
    return m_optionsBox && m_optionsBox->isVisible() ? m_optionsBox : nullptr;
}

QCheckBox *FilterPopup::groupBox(int group) const
{
    return group >= 0 && group < static_cast<int>(m_groups.size()) ? m_groups[static_cast<std::size_t>(group)] : nullptr;
}

QString FilterPopup::startFolderName() const
{
    const QString folder = QFileInfo(QDir::cleanPath(m_list.folderPath())).fileName();
    return folder.isEmpty() ? QDir::toNativeSeparators(m_list.folderPath()) : folder;
}

void FilterPopup::refresh()
{
    if (m_refreshing || !isVisible())
        return;
    m_refreshing = true;
    refreshMenu();
    if (m_column && !m_list.filterColumns().contains(*m_column))
        closeOptions(); // Folder without results
    else if (m_optionsBox)
        refreshOptions();
    place();
    m_refreshing = false;
}

void FilterPopup::refreshMenu()
{
    const core::ColumnFilters &filters = m_list.columnFilters();
    const QLocale locale;
    std::vector<FilterMenuList::Row> rows;
    for (const core::FileListColumn column : m_list.filterColumns()) {
        FilterMenuList::Row row;
        row.column = column;
        row.name = m_list.model()->headerData(static_cast<int>(column), Qt::Horizontal).toString();
        row.value = FilterTexts::value(column, filters[column], locale, startFolderName());
        row.notShown = column != core::FileListColumn::Folder && !m_list.isColumnVisible(column);
        rows.push_back(std::move(row));
    }
    if (filters.any())
        rows.push_back({std::nullopt, FilterTexts::clearAll(), {}, false});
    m_menu->setRows(std::move(rows));
}

void FilterPopup::openOptions(int row, bool focus)
{
    if (row < 0 || row >= static_cast<int>(m_menu->rows().size()) || !m_menu->rows()[static_cast<std::size_t>(row)].column)
        return;
    m_menu->setCurrentRow(row);
    const core::FileListColumn column = *m_menu->rows()[static_cast<std::size_t>(row)].column;
    if (m_column != column || !m_optionsBox) {
        m_column = column;
        buildOptions();
    }
    m_optionsBox->show();
    place();
    if (focus) {
        // The first field, or the first check box.
        QWidget *first = m_contains ? static_cast<QWidget *>(m_contains)
                         : m_find   ? static_cast<QWidget *>(m_find)
                         : m_listView ? static_cast<QWidget *>(m_listView)
                                        : static_cast<QWidget *>(m_groups[0]);
        if (first)
            first->setFocus(Qt::TabFocusReason);
    }
}

void FilterPopup::closeOptions()
{
    if (m_optionsBox) {
        m_optionsBox->deleteLater();
        m_optionsBox->hide();
        m_optionsBox = nullptr;
    }
    m_column.reset();
    m_contains = m_without = m_find = m_sizeFrom = m_sizeTo = nullptr;
    m_listView = nullptr;
    m_listModel = nullptr;
    m_allLink = m_noneLink = m_clearLink = nullptr;
    m_groups.fill(nullptr);
    m_groupCounts.fill(nullptr);
    m_unitFrom = m_unitTo = nullptr;
    m_dateFrom = m_dateTo = nullptr;
    m_menu->setFocus(Qt::OtherFocusReason);
    place();
}

QToolButton *FilterPopup::makeLink(const QString &text, QWidget *parent)
{
    return new LinkButton(text, parent);
}

void FilterPopup::buildOptions()
{
    if (m_optionsBox) {
        m_optionsBox->deleteLater();
        m_optionsBox->hide();
    }
    m_contains = m_without = m_find = m_sizeFrom = m_sizeTo = nullptr;
    m_listView = nullptr;
    m_listModel = nullptr;
    m_allLink = m_noneLink = m_clearLink = nullptr;
    m_groups.fill(nullptr);
    m_groupCounts.fill(nullptr);
    m_unitFrom = m_unitTo = nullptr;
    m_dateFrom = m_dateTo = nullptr;

    m_optionsBox = new OptionsBox(this);
    m_optionsBox->setObjectName(QStringLiteral("filterOptions"));
    auto *layout = new QVBoxLayout(m_optionsBox);
    layout->setContentsMargins(12, 8, 12, 8);
    layout->setSpacing(3);
    const core::FileListColumn column = *m_column;
    const core::FilterKind kind = core::filterKind(column);
    const auto caption = [&](const QString &text, bool space) {
        auto *label = new QLabel(text, m_optionsBox);
        QPalette colors = label->palette();
        colors.setColor(QPalette::WindowText, dimColor(colors));
        label->setPalette(colors);
        if (space)
            layout->addSpacing(5);
        layout->addWidget(label);
        return label;
    };

    switch (kind) {
    case core::FilterKind::Name: {
        caption(FilterTexts::contains(), false);
        m_contains = new QLineEdit(m_optionsBox);
        m_contains->setObjectName(QStringLiteral("filterContains"));
        m_contains->setAccessibleName(FilterTexts::contains());
        layout->addWidget(m_contains);
        caption(FilterTexts::doesNotContain(), true);
        m_without = new QLineEdit(m_optionsBox);
        m_without->setObjectName(QStringLiteral("filterWithout"));
        m_without->setAccessibleName(FilterTexts::doesNotContain());
        layout->addWidget(m_without);
        connect(m_contains, &QLineEdit::textEdited, this, [this](const QString &text) { m_list.setSearchText(text); });
        connect(m_without, &QLineEdit::textEdited, this, [this] { applyOptions(); });
        break;
    }
    case core::FilterKind::List:
    case core::FilterKind::Attributes: {
        m_find = new QLineEdit(m_optionsBox);
        m_find->setObjectName(QStringLiteral("filterFind"));
        m_find->setPlaceholderText(FilterTexts::findInList());
        m_find->setAccessibleName(FilterTexts::findInList());
        m_find->setClearButtonEnabled(true);
        layout->addWidget(m_find);
        m_listModel = new CheckListModel(m_optionsBox);
        m_listView = new QListView(m_optionsBox);
        m_listView->setObjectName(QStringLiteral("filterList"));
        m_listView->setModel(m_listModel);
        m_listView->setItemDelegate(new CheckListDelegate(m_listView));
        m_listView->setFrameShape(QFrame::NoFrame);
        m_listView->setUniformItemSizes(true);
        m_listView->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_listView->viewport()->setAutoFillBackground(false);
        layout->addWidget(m_listView);
        auto *tools = new QHBoxLayout;
        tools->setSpacing(4);
        m_allLink = makeLink(FilterTexts::all(), m_optionsBox);
        m_noneLink = makeLink(FilterTexts::none(), m_optionsBox);
        tools->addWidget(m_allLink);
        tools->addWidget(m_noneLink);
        tools->addStretch(1);
        layout->addLayout(tools);
        connect(m_find, &QLineEdit::textChanged, this, [this] { refreshOptions(); place(); });
        connect(m_listView, &QListView::clicked, this, [this](const QModelIndex &index) {
            m_listModel->toggle(index.row());
            applyOptions();
        });
        connect(m_allLink, &QToolButton::clicked, this, [this] {
            m_listModel->tickShown();
            applyOptions();
        });
        connect(m_noneLink, &QToolButton::clicked, this, [this] { setFilter({}); });
        break;
    }
    case core::FilterKind::Size:
    case core::FilterKind::Date: {
        const bool size = kind == core::FilterKind::Size;
        for (int group = 0; group < static_cast<int>(m_groups.size()); ++group) {
            auto *line = new QHBoxLayout;
            line->setSpacing(6);
            auto *box = new QCheckBox(size ? FilterTexts::sizeGroup(group) : FilterTexts::dateGroup(group), m_optionsBox);
            box->setObjectName(QStringLiteral("filterGroup%1").arg(group));
            useTickStyle(box);
            auto *count = new QLabel(m_optionsBox);
            QPalette colors = count->palette();
            colors.setColor(QPalette::WindowText, dimColor(colors));
            count->setPalette(colors);
            line->addWidget(box);
            line->addWidget(count);
            line->addStretch(1);
            layout->addLayout(line);
            m_groups[static_cast<std::size_t>(group)] = box;
            m_groupCounts[static_cast<std::size_t>(group)] = count;
            connect(box, &QCheckBox::toggled, this, [this] { applyOptions(); });
        }
        caption(FilterTexts::ownRange(), true);
        const int labelWidth = std::max(QFontMetrics(font()).horizontalAdvance(size ? FilterTexts::sizeFrom() : FilterTexts::dateFrom()),
                                        QFontMetrics(font()).horizontalAdvance(size ? FilterTexts::sizeTo() : FilterTexts::dateTo()))
                               + 4;
        for (const bool to : {false, true}) {
            auto *line = new QHBoxLayout;
            line->setSpacing(6);
            auto *label = new QLabel(size ? (to ? FilterTexts::sizeTo() : FilterTexts::sizeFrom())
                                          : (to ? FilterTexts::dateTo() : FilterTexts::dateFrom()),
                                     m_optionsBox);
            label->setFixedWidth(labelWidth);
            line->addWidget(label);
            if (size) {
                auto *field = new QLineEdit(m_optionsBox);
                field->setObjectName(to ? QStringLiteral("filterSizeTo") : QStringLiteral("filterSizeFrom"));
                field->setAccessibleName(label->text());
                field->setFixedWidth(80);
                auto *unit = new SizeUnitBox(m_optionsBox);
                unit->setObjectName(to ? QStringLiteral("filterUnitTo") : QStringLiteral("filterUnitFrom"));
                for (const core::SizeUnit each : {core::SizeUnit::Bytes, core::SizeUnit::KB, core::SizeUnit::MB, core::SizeUnit::GB})
                    unit->addItem(FilterTexts::sizeUnit(each), static_cast<int>(each));
                unit->setCurrentIndex(2); // MB
                line->addWidget(field);
                line->addWidget(unit);
                (to ? m_sizeTo : m_sizeFrom) = field;
                (to ? m_unitTo : m_unitFrom) = unit;
                connect(field, &QLineEdit::textEdited, this, [this] { applyOptions(); });
                connect(unit, &QComboBox::activated, this, [this] { applyOptions(); });
            } else {
                auto *field = new QDateEdit(m_optionsBox);
                field->setObjectName(to ? QStringLiteral("filterDateTo") : QStringLiteral("filterDateFrom"));
                field->setAccessibleName(label->text());
                field->setCalendarPopup(true);
                field->setDisplayFormat(QLocale().dateFormat(QLocale::ShortFormat));
                field->setMinimumDate(kNoDate);
                field->setSpecialValueText(QStringLiteral(" "));
                field->setDate(kNoDate);
                field->calendarWidget()->installEventFilter(this);
                line->addWidget(field, 1);
                (to ? m_dateTo : m_dateFrom) = field;
                connect(field, &QDateEdit::dateChanged, this, [this] { applyOptions(); });
            }
            line->addStretch(size ? 1 : 0);
            layout->addLayout(line);
        }
        m_clearLink = makeLink(FilterTexts::clear(), m_optionsBox);
        layout->addSpacing(3);
        layout->addWidget(m_clearLink, 0, Qt::AlignLeft);
        connect(m_clearLink, &QToolButton::clicked, this, [this] { setFilter({}); });
        break;
    }
    }
    m_optionsBox->setFixedWidth(kOptionsWidth);
    for (QWidget *child : m_optionsBox->findChildren<QWidget *>(Qt::FindDirectChildrenOnly))
        child->installEventFilter(this);
    refreshOptions();
}

void FilterPopup::refreshOptions()
{
    if (!m_optionsBox || !m_column)
        return;
    const core::FileListColumn column = *m_column;
    const core::ColumnFilter &filter = m_list.columnFilters()[column];
    const QLocale locale;
    const auto setText = [](QLineEdit *field, const QString &text) {
        if (field && field->text() != text && !field->hasFocus())
            field->setText(text);
    };
    switch (core::filterKind(column)) {
    case core::FilterKind::Name:
        if (m_contains->text() != m_list.searchText())
            m_contains->setText(m_list.searchText()); // one text: changes in either place show in both
        setText(m_without, filter.without);
        break;
    case core::FilterKind::List:
    case core::FilterKind::Attributes: {
        const std::vector<core::FileListModel::FilterEntry> entries = m_list.filterEntries(column);
        const bool attributes = core::filterKind(column) == core::FilterKind::Attributes;
        std::vector<CheckListModel::Entry> rows;
        rows.reserve(entries.size());
        for (const auto &entry : entries) {
            const QString label = attributes ? FilterTexts::attribute(static_cast<quint8>(entry.key.toUInt()))
                                             : FilterTexts::listLabel(column, entry.key, entry.label, startFolderName());
            const bool ticked = attributes ? (filter.attributes & entry.key.toUInt()) != 0 : filter.ticked.contains(entry.key);
            rows.push_back({entry.key, label, locale.toString(entry.count), ticked});
        }
        // The current row stays on its value when the rows change.
        const QModelIndex currentIndex = m_listView->currentIndex();
        const QString current = currentIndex.isValid() ? currentIndex.data(CheckListModel::KeyRole).toString() : QString();
        m_listModel->setEntries(std::move(rows));
        m_listModel->setFind(m_find->text().trimmed());
        const int currentRow = m_listModel->rowOfKey(current);
        if (currentRow >= 0 && m_listView->currentIndex().row() != currentRow)
            m_listView->setCurrentIndex(m_listModel->index(currentRow));
        m_find->setVisible(m_listModel->allCount() > kFindFrom);
        const int rowHeight = m_listView->sizeHintForRow(0) > 0 ? m_listView->sizeHintForRow(0) : fontMetrics().height() + 4;
        m_listView->setFixedHeight(std::min(kListMaxHeight, std::max(1, m_listModel->rowCount()) * rowHeight + 2));
        if (!m_listView->currentIndex().isValid() && m_listModel->rowCount() > 0)
            m_listView->setCurrentIndex(m_listModel->index(0));
        break;
    }
    case core::FilterKind::Size:
    case core::FilterKind::Date: {
        const std::vector<core::FileListModel::FilterEntry> entries = m_list.filterEntries(column);
        for (std::size_t g = 0; g < m_groups.size() && g < entries.size(); ++g) {
            const QSignalBlocker block(m_groups[g]);
            m_groups[g]->setChecked(filter.groups & (1u << g));
            m_groupCounts[g]->setText(locale.toString(entries[g].count));
        }
        if (core::filterKind(column) == core::FilterKind::Size) {
            const auto showBound = [&](QLineEdit *field, QComboBox *unit, const std::optional<core::SizeBound> &bound) {
                if (field->hasFocus() || unit->hasFocus())
                    return; // the user is typing there
                const bool typedSame = bound ? core::parseFilterNumber(field->text()) == bound->amount
                                             : !core::parseFilterNumber(field->text());
                if (!typedSame)
                    field->setText(bound ? locale.toString(bound->amount, 'f', QLocale::FloatingPointShortest) : QString());
                if (bound)
                    unit->setCurrentIndex(static_cast<int>(bound->unit));
            };
            showBound(m_sizeFrom, m_unitFrom, filter.sizeFrom);
            showBound(m_sizeTo, m_unitTo, filter.sizeTo);
        } else {
            const QSignalBlocker blockFrom(m_dateFrom);
            const QSignalBlocker blockTo(m_dateTo);
            m_dateFrom->setDate(filter.dateFrom.value_or(kNoDate));
            m_dateTo->setDate(filter.dateTo.value_or(kNoDate));
        }
        m_clearLink->setVisible(filter.isSet());
        break;
    }
    }
    m_optionsBox->adjustSize();
}

void FilterPopup::applyOptions()
{
    if (!m_column || m_refreshing)
        return;
    const core::FileListColumn column = *m_column;
    core::ColumnFilter filter = m_list.columnFilters()[column];
    switch (core::filterKind(column)) {
    case core::FilterKind::Name:
        filter.without = m_without->text();
        break;
    case core::FilterKind::List:
        filter.ticked = m_listModel->tickedKeys();
        break;
    case core::FilterKind::Attributes:
        filter.attributes = 0;
        for (const QString &key : m_listModel->tickedKeys())
            filter.attributes |= static_cast<quint8>(key.toUInt());
        break;
    case core::FilterKind::Size:
    case core::FilterKind::Date: {
        filter.groups = 0;
        for (std::size_t g = 0; g < m_groups.size(); ++g) {
            if (m_groups[g]->isChecked())
                filter.groups |= static_cast<quint8>(1u << g);
        }
        if (core::filterKind(column) == core::FilterKind::Size) {
            const auto bound = [](QLineEdit *field, QComboBox *unit) -> std::optional<core::SizeBound> {
                const std::optional<double> amount = core::parseFilterNumber(field->text());
                if (!amount)
                    return std::nullopt;
                return core::SizeBound{*amount, static_cast<core::SizeUnit>(unit->currentData().toInt())};
            };
            filter.sizeFrom = bound(m_sizeFrom, m_unitFrom);
            filter.sizeTo = bound(m_sizeTo, m_unitTo);
        } else {
            const auto day = [](QDateEdit *field) -> std::optional<QDate> {
                return field->date() == kNoDate ? std::nullopt : std::optional<QDate>(field->date());
            };
            filter.dateFrom = day(m_dateFrom);
            filter.dateTo = day(m_dateTo);
        }
        break;
    }
    }
    setFilter(filter);
}

void FilterPopup::setFilter(const core::ColumnFilter &filter)
{
    if (!m_column)
        return;
    m_list.setColumnFilter(*m_column, filter); // the popup follows with refresh()
}

void FilterPopup::place()
{
    const QSize menuSize = m_menu->sizeHint();
    QRect menu(m_menuTopLeft, menuSize);
    const QScreen *screen = QGuiApplication::screenAt(m_menuTopLeft);
    const QRect available = screen ? screen->availableGeometry() : QRect(QPoint(0, 0), QSize(4000, 3000));
    // The menu stays on the screen.
    if (menu.right() > available.right())
        menu.moveRight(available.right());
    if (menu.left() < available.left())
        menu.moveLeft(available.left());
    if (menu.bottom() > available.bottom())
        menu.moveBottom(available.bottom());
    QRect whole = menu;
    QRect options;
    if (m_optionsBox && m_optionsBox->isVisibleTo(this)) {
        const QSize size = m_optionsBox->sizeHint().expandedTo(QSize(kOptionsWidth, 0));
        const int row = m_menu->currentRow();
        const int top = menu.top() + (row >= 0 ? m_menu->rowRect(row).top() - 4 : 0);
        options = QRect(QPoint(menu.right() + 1 + kGap, top), size);
        if (options.right() > available.right())
            options.moveRight(menu.left() - 1 - kGap); // no room: to the left
        if (options.bottom() > available.bottom())
            options.moveBottom(available.bottom());
        whole = menu.united(options);
    }
    setGeometry(whole);
    m_menu->setGeometry(QRect(menu.topLeft() - whole.topLeft(), menuSize));
    if (!options.isEmpty())
        m_optionsBox->setGeometry(QRect(options.topLeft() - whole.topLeft(), options.size()));
    update();
}

void FilterPopup::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QPalette colors = palette();
    const bool dark = colors.color(QPalette::Window).lightness() < 128;
    const QColor fill = dark ? mixed(colors.color(QPalette::Window), Qt::white, 0.05) : colors.color(QPalette::Base);
    QColor border = colors.color(QPalette::Text);
    border.setAlphaF(dark ? 0.28f : 0.25f);
    painter.setPen(QPen(border, 1));
    painter.setBrush(fill);
    for (QWidget *box : {static_cast<QWidget *>(m_menu), m_optionsBox}) {
        if (box && box->isVisibleTo(this))
            painter.drawRoundedRect(QRectF(box->geometry()).adjusted(0.5, 0.5, -0.5, -0.5), 5, 5);
    }
}

bool FilterPopup::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Show && m_dateFrom && watched == m_dateFrom->calendarWidget()) {
        if (m_dateFrom->date() == kNoDate)
            m_dateFrom->calendarWidget()->setCurrentPage(QDate::currentDate().year(), QDate::currentDate().month());
    }
    if (event->type() == QEvent::Show && m_dateTo && watched == m_dateTo->calendarWidget()) {
        if (m_dateTo->date() == kNoDate)
            m_dateTo->calendarWidget()->setCurrentPage(QDate::currentDate().year(), QDate::currentDate().month());
    }
    if (event->type() != QEvent::KeyPress || !m_optionsBox || !m_optionsBox->isAncestorOf(qobject_cast<QWidget *>(watched)))
        return QWidget::eventFilter(watched, event);
    auto *key = static_cast<QKeyEvent *>(event);
    if (key->modifiers() & ~Qt::KeypadModifier)
        return QWidget::eventFilter(watched, event);
    auto *field = qobject_cast<QLineEdit *>(watched);
    switch (key->key()) {
    case Qt::Key_Escape:
        closeOptions(); // one level
        return true;
    case Qt::Key_Left:
        if (field && field->cursorPosition() > 0)
            break;
        if (qobject_cast<QDateEdit *>(watched) || qobject_cast<QComboBox *>(watched))
            break;
        closeOptions();
        return true;
    case Qt::Key_Up:
    case Qt::Key_Down: {
        const bool down = key->key() == Qt::Key_Down;
        if (watched == m_listView) {
            // Inside the list; past its ends, to the field above or the links below.
            const int next = m_listView->currentIndex().row() + (down ? 1 : -1);
            if (next >= 0 && next < m_listModel->rowCount()) {
                m_listView->setCurrentIndex(m_listModel->index(next));
                return true;
            }
        }
        if (qobject_cast<QDateEdit *>(watched) || qobject_cast<QComboBox *>(watched))
            break; // they step their value
        // The next or previous field of the options.
        QList<QWidget *> chain;
        for (QWidget *child : m_optionsBox->findChildren<QWidget *>(Qt::FindDirectChildrenOnly)) {
            if (child->isVisibleTo(m_optionsBox) && (child->focusPolicy() & Qt::TabFocus) && child->isEnabled())
                chain.append(child);
        }
        // In the order they are shown, top to bottom, left to right.
        std::sort(chain.begin(), chain.end(), [](QWidget *a, QWidget *b) {
            return a->y() != b->y() ? a->y() < b->y() : a->x() < b->x();
        });
        const qsizetype at = chain.indexOf(static_cast<QWidget *>(watched));
        const qsizetype next = at + (down ? 1 : -1);
        if (at >= 0 && next >= 0 && next < chain.size())
            chain[next]->setFocus(Qt::TabFocusReason);
        return true;
    }
    case Qt::Key_Space:
        if (watched == m_listView && m_listView->currentIndex().isValid()) {
            m_listModel->toggle(m_listView->currentIndex().row());
            applyOptions();
            return true;
        }
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (watched == m_listView && m_listView->currentIndex().isValid()) {
            m_listModel->toggle(m_listView->currentIndex().row());
            applyOptions();
            return true;
        }
        if (field)
            return true; // the change is already in
        break;
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}

void FilterPopup::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    emit closed();
}

} // namespace duo::app
