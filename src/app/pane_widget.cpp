#include "pane_widget.h"

#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>

#include "duo/core/window_metrics.h"

namespace duo::app {

namespace {

constexpr int kBorder = 2; // room for the active accent border

} // namespace

PaneWidget::PaneWidget(core::WindowLayoutState &state, core::PaneSide side, QWidget *parent)
    : QWidget(parent)
    , m_state(state)
    , m_side(side)
{
    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);
    setMinimumWidth(core::minimumPaneWidth());

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(kBorder + 4, kBorder + 4, kBorder + 4, kBorder + 4);
    layout->setSpacing(4);

    m_places = addPart(layout);
    m_tabs = addPart(layout);
    m_navigation = addPart(layout);

    auto *body = new QHBoxLayout;
    body->setSpacing(4);
    m_tree = addPart(body, 1);
    m_list = addPart(body, 2);
    layout->addLayout(body, 1);

    m_status = addPart(layout);

    refresh();
}

QLabel *PaneWidget::addPart(QLayout *layout, int stretch)
{
    auto *label = new QLabel(this);
    label->setFrameShape(QFrame::StyledPanel);
    label->setMargin(3);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    label->setMinimumWidth(1); // long paths must not widen the pane
    if (auto *box = qobject_cast<QBoxLayout *>(layout))
        box->addWidget(label, stretch);
    else
        layout->addWidget(label);
    return label;
}

bool PaneWidget::isActive() const
{
    return m_state.activePane() == m_side;
}

QString PaneWidget::sideName() const
{
    return m_side == core::PaneSide::Left ? tr("Left pane") : tr("Right pane");
}

void PaneWidget::refresh()
{
    const QString side = sideName();
    QString folder = core::activeFolderPath(m_state.pane(m_side));
    folder = folder.isEmpty() ? tr("(no folder)") : QDir::toNativeSeparators(folder);

    m_places->setText(tr("%1: Places | Mine").arg(side));
    m_tabs->setText(tr("%1: Tabs: %2").arg(side, folder));
    m_navigation->setText(tr("%1: Navigation: %2").arg(side, folder));
    m_tree->setText(tr("%1: Tree").arg(side));
    m_list->setText(tr("%1: List").arg(side));
    m_status->setText(tr("%1: Pane status bar").arg(side));
    update(); // the active border
}

void PaneWidget::mousePressEvent(QMouseEvent *event)
{
    m_state.setActivePane(m_side);
    QWidget::mousePressEvent(event);
}

void PaneWidget::paintEvent(QPaintEvent *event)
{
    QWidget::paintEvent(event);
    QPainter painter(this);
    const bool active = isActive();
    const int width = active ? kBorder : 1;
    const QColor color = palette().color(active ? QPalette::Highlight : QPalette::Mid);
    const QRect r = rect();
    painter.fillRect(QRect(r.left(), r.top(), r.width(), width), color);
    painter.fillRect(QRect(r.left(), r.bottom() - width + 1, r.width(), width), color);
    painter.fillRect(QRect(r.left(), r.top(), width, r.height()), color);
    painter.fillRect(QRect(r.right() - width + 1, r.top(), width, r.height()), color);
}

} // namespace duo::app
