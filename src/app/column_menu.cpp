#include "column_menu.h"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QProxyStyle>
#include <QStyleOptionMenuItem>
#include <QWidgetAction>

#include "duo/core/list/file_list_columns.h"

namespace duo::app {

namespace {

QString normalizedForSearch(const QString &text)
{
    return text.normalized(QString::NormalizationForm_C).toCaseFolded();
}

// Our own check mark for the menu's check boxes. On Windows the windows11 style draws its
// check mark with a glyph of the "Segoe Fluent Icons" font, and DUO's empty placeholder font of
// that family (titlebar_fonts.h) makes it invisible. A small tick in the item's text colour
// instead, in the place the style keeps for it; the same on every OS.
class MenuCheckStyle : public QProxyStyle
{
public:
    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter,
                     const QWidget *widget) const override
    {
        const auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(option);
        if (element != CE_MenuItem || !item || item->checkType == QStyleOptionMenuItem::NotCheckable) {
            QProxyStyle::drawControl(element, option, painter, widget);
            return;
        }
        QStyleOptionMenuItem plain = *item;
        plain.checked = false;
        QProxyStyle::drawControl(element, &plain, painter, widget);
        if (!item->checked)
            return;
        // The tick in a square at the left end of the item, before the text.
        const int side = qMin(item->rect.height(), 16);
        const QRectF box(item->rect.left() + 10, item->rect.center().y() - side / 2.0 + 0.5, side,
                         side);
        QPainterPath tick;
        tick.moveTo(box.left() + side * 0.22, box.top() + side * 0.52);
        tick.lineTo(box.left() + side * 0.42, box.top() + side * 0.72);
        tick.lineTo(box.left() + side * 0.80, box.top() + side * 0.30);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        const QPalette::ColorGroup group =
            (item->state & State_Enabled) ? QPalette::Normal : QPalette::Disabled;
        painter->setPen(QPen(item->palette.color(group, QPalette::Text), 1.3, Qt::SolidLine,
                             Qt::RoundCap, Qt::RoundJoin));
        painter->drawPath(tick);
        painter->restore();
    }
};

core::FileListColumn columnOf(const QAction *action)
{
    return static_cast<core::FileListColumn>(action->data().toInt());
}

} // namespace

ColumnMenu::ColumnMenu(core::PaneList &list, QWidget *parent)
    : QMenu(parent)
    , m_list(list)
{
    setAttribute(Qt::WA_DeleteOnClose);
    auto *checkStyle = new MenuCheckStyle; // the application style, our check mark
    checkStyle->setParent(this);
    setStyle(checkStyle);

    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Find a column"));
    m_search->setClearButtonEnabled(true);
    auto *searchAction = new QWidgetAction(this);
    searchAction->setDefaultWidget(m_search);
    addAction(searchAction);
    addSeparator();

    const core::FileListModel *model = m_list.model();
    for (const core::ColumnState &state : m_list.columns()) {
        const auto column = core::fileListColumnFromId(state.id);
        if (!column || *column == core::FileListColumn::Name)
            continue; // Name is always shown
        QAction *action =
            addAction(model->headerData(static_cast<int>(*column), Qt::Horizontal).toString());
        action->setCheckable(true);
        action->setData(static_cast<int>(*column));
        connect(action, &QAction::triggered, this, [this, action](bool checked) {
            m_list.setColumnVisible(columnOf(action), checked);
            syncChecks(); // in case Core did not take it
        });
        m_columnActions.append(action);
    }
    syncChecks();

    connect(m_search, &QLineEdit::textChanged, this, &ColumnMenu::filter);
    m_search->installEventFilter(this);
    connect(&m_list, &core::PaneList::viewChanged, this, &ColumnMenu::syncChecks);
}

void ColumnMenu::syncChecks()
{
    for (QAction *action : std::as_const(m_columnActions))
        action->setChecked(m_list.isColumnVisible(columnOf(action)));
}

void ColumnMenu::filter(const QString &text)
{
    const QString needle = normalizedForSearch(text.trimmed());
    for (QAction *action : std::as_const(m_columnActions))
        action->setVisible(needle.isEmpty() || normalizedForSearch(action->text()).contains(needle));
}

bool ColumnMenu::eventFilter(QObject *watched, QEvent *event)
{
    // Down (or Enter) in the search field goes to the first column shown in the list.
    if (watched == m_search && event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Down || key == Qt::Key_Return || key == Qt::Key_Enter) {
            for (QAction *action : std::as_const(m_columnActions)) {
                if (action->isVisible()) {
                    setFocus(Qt::OtherFocusReason);
                    setActiveAction(action);
                    break;
                }
            }
            return true;
        }
    }
    return QMenu::eventFilter(watched, event);
}

void ColumnMenu::showEvent(QShowEvent *event)
{
    QMenu::showEvent(event);
    m_search->setFocus(Qt::PopupFocusReason);
}

void ColumnMenu::mousePressEvent(QMouseEvent *event)
{
    m_pressedInside = rect().contains(event->position().toPoint());
    QMenu::mousePressEvent(event);
}

void ColumnMenu::mouseReleaseEvent(QMouseEvent *event)
{
    // A column: toggle it and keep the menu open. Only for a click that started in the menu
    // (not the release of the click that opened it).
    QAction *action = actionAt(event->position().toPoint());
    if (m_pressedInside && action && m_columnActions.contains(action)
        && event->button() == Qt::LeftButton) {
        m_pressedInside = false;
        action->trigger();
        return;
    }
    m_pressedInside = false;
    QMenu::mouseReleaseEvent(event);
}

void ColumnMenu::keyPressEvent(QKeyEvent *event)
{
    QAction *active = activeAction();
    const bool onColumn = active && m_columnActions.contains(active);
    switch (event->key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        if (onColumn)
            active->trigger(); // the menu stays open
        return;
    case Qt::Key_Escape:
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_Tab:
    case Qt::Key_Backtab:
        QMenu::keyPressEvent(event);
        return;
    default:
        break;
    }
    // Any other key is typing: it goes to the search field (QMenu would jump by letter).
    if (!event->text().isEmpty() || event->key() == Qt::Key_Backspace
        || event->key() == Qt::Key_Delete) {
        m_search->setFocus(Qt::OtherFocusReason);
        QCoreApplication::sendEvent(m_search, event);
        return;
    }
    QMenu::keyPressEvent(event);
}

} // namespace duo::app
