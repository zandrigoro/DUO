#include "search_row.h"

#include "filter_chips.h"
#include "filter_popup.h"

#include <QApplication>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QProxyStyle>
#include <QStyleOption>
#include <QSignalBlocker>

namespace duo::app {

namespace {

constexpr int kGlyph = 12; // logical pixels, as the other buttons of the pane

// The tick of the box drawn by DUO: the windows11 style draws it with a glyph of "Segoe Fluent Icons", which DUO's
// empty placeholder font of that family makes invisible (as in menus, menu_check_style.h). A ticked box is
// filled with the accent colour and gets a painted tick; an empty one is the application style's own.
class TickStyle : public QProxyStyle
{
public:
    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter,
                       const QWidget *widget) const override
    {
        if (element != PE_IndicatorCheckBox || !(option->state & State_On)) {
            // The application style itself: its copy, the base of this proxy, does not follow DUO's dark theme.
            QApplication::style()->drawPrimitive(element, option, painter, widget);
            return;
        }
        paintTickBox(*painter, option->rect, option->palette, true, option->state & State_Enabled);
    }
    void drawControl(ControlElement element, const QStyleOption *option, QPainter *painter,
                     const QWidget *widget) const override
    {
        // The box through this proxy (drawPrimitive above), the text by the application style.
        if (element == CE_CheckBox) {
            QStyleOptionButton box = *qstyleoption_cast<const QStyleOptionButton *>(option);
            box.rect = QApplication::style()->subElementRect(SE_CheckBoxIndicator, &box, widget);
            drawPrimitive(PE_IndicatorCheckBox, &box, painter, widget);
            QStyleOptionButton label = *qstyleoption_cast<const QStyleOptionButton *>(option);
            label.rect = QApplication::style()->subElementRect(SE_CheckBoxContents, &label, widget);
            QApplication::style()->drawControl(CE_CheckBoxLabel, &label, painter, widget);
            if (option->state & State_HasFocus) {
                QStyleOptionFocusRect focus;
                focus.QStyleOption::operator=(*option);
                focus.rect = QApplication::style()->subElementRect(SE_CheckBoxFocusRect, &label, widget);
                QApplication::style()->drawPrimitive(PE_FrameFocusRect, &focus, painter, widget);
            }
            return;
        }
        QApplication::style()->drawControl(element, option, painter, widget);
    }
};

} // namespace

void paintTickBox(QPainter &painter, const QRect &rect, const QPalette &palette, bool ticked, bool enabled)
{
    const QPalette::ColorGroup group = enabled ? QPalette::Normal : QPalette::Disabled;
    const qreal side = qMin(rect.width(), rect.height()) - 1;
    const QRectF box(rect.center().x() - side / 2 + 0.5, rect.center().y() - side / 2 + 0.5, side, side);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    if (!ticked) {
        QColor border = palette.color(group, QPalette::Text);
        border.setAlphaF(0.55f);
        painter.setPen(QPen(border, 1));
        painter.setBrush(palette.color(group, QPalette::Base));
        painter.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
        painter.restore();
        return;
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(palette.color(group, QPalette::Accent));
    painter.drawRoundedRect(box, 3, 3);
    QPainterPath tick;
    tick.moveTo(box.left() + side * 0.24, box.top() + side * 0.52);
    tick.lineTo(box.left() + side * 0.42, box.top() + side * 0.70);
    tick.lineTo(box.left() + side * 0.78, box.top() + side * 0.32);
    painter.setPen(QPen(palette.color(group, QPalette::HighlightedText), 1.5, Qt::SolidLine, Qt::RoundCap,
                        Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(tick);
    painter.restore();
}

void useTickStyle(QCheckBox *box)
{
    auto *tickStyle = new TickStyle;
    tickStyle->setParent(box);
    box->setStyle(tickStyle);
}

void paintLens(QPainter &painter, const QRectF &box, const QColor &color)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal pen = std::max<qreal>(1.2, box.width() / 9.0);
    painter.setPen(QPen(color, pen, Qt::SolidLine, Qt::RoundCap));
    painter.setBrush(Qt::NoBrush);
    const qreal diameter = box.width() * 0.62;
    const QRectF glass(box.left() + pen / 2, box.top() + pen / 2, diameter, diameter);
    painter.drawEllipse(glass);
    const qreal offset = diameter * 0.5 * 0.7071; // the rim at 45 degrees
    const QPointF rim = glass.center() + QPointF(offset, offset);
    painter.drawLine(rim, QPointF(box.right() - pen / 2, box.bottom() - pen / 2));
    painter.restore();
}

SearchButton::SearchButton(QWidget *parent)
    : QToolButton(parent)
{
    setAutoRaise(true);
    setCheckable(true);
    setFocusPolicy(Qt::TabFocus);
    setRowShown(false, {});
}

void SearchButton::setRowShown(bool shown, const QString &shortcut)
{
    setChecked(shown);
    const QString text = shown ? tr("Hide search") : tr("Search (%1)").arg(shortcut);
    setToolTip(text);
    setAccessibleName(text);
}

QSize SearchButton::sizeHint() const
{
    return {kGlyph + 12, kGlyph + 8};
}

void SearchButton::paintEvent(QPaintEvent *event)
{
    QToolButton::paintEvent(event); // the hover, pressed and checked panel
    QPainter painter(this);
    const QColor color = palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled,
                                         QPalette::ButtonText);
    paintLens(painter, QRectF((width() - kGlyph) / 2.0, (height() - kGlyph) / 2.0, kGlyph, kGlyph), color);
}

SearchRow::SearchRow(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    m_field = new QLineEdit(this);
    m_field->setObjectName(QStringLiteral("searchField"));
    m_field->setPlaceholderText(tr("Filter by name"));
    m_field->setAccessibleName(tr("Filter by name"));
    m_field->setClearButtonEnabled(true);
    // As in the mockup: up to about 330 logical pixels, narrower in a narrow pane.
    m_field->setMaximumWidth(330);
    m_field->setMinimumWidth(120);
    layout->addWidget(m_field, 1);
    //: The tick next to the search field: look for the name in all subfolders too.
    m_subfolders = new QCheckBox(tr("in subfolders"), this);
    m_subfolders->setObjectName(QStringLiteral("searchSubfolders"));
    m_subfolders->setFocusPolicy(Qt::TabFocus); // a click leaves the cursor in the field
    useTickStyle(m_subfolders);
    m_subfolders->setToolTip(tr("Look in all subfolders too (Ins in the field)"));
    layout->addWidget(m_subfolders);
    // Filters by column (task 036): the button, then the chips of the filters set.
    m_filters = new FiltersButton(this);
    layout->addWidget(m_filters);
    m_chips = new FilterChips(false, this);
    layout->addWidget(m_chips, 1);
    m_layout = layout;

    connect(m_field, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (!signalsBlocked())
            emit textEdited(text); // typed, pasted, or cleared with ✕
    });
    connect(m_subfolders, &QCheckBox::toggled, this, [this](bool on) {
        if (!signalsBlocked())
            emit subfoldersToggled(on);
    });
    m_field->installEventFilter(this);
}

void SearchRow::setState(const QString &text, bool inSubfolders)
{
    const QSignalBlocker blockRow(this);
    if (m_field->text() != text)
        m_field->setText(text);
    m_subfolders->setChecked(inSubfolders);
}

bool SearchRow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_field && event->type() == QEvent::KeyPress) {
        const auto *key = static_cast<QKeyEvent *>(event);
        const Qt::KeyboardModifiers modifiers = key->modifiers() & ~Qt::KeypadModifier;
        if (modifiers == Qt::NoModifier) {
            switch (key->key()) {
            case Qt::Key_Escape:
                if (m_field->text().isEmpty())
                    emit leaveRequested();
                else
                    m_field->clear();
                return true;
            case Qt::Key_Return:
            case Qt::Key_Enter:
                emit enterRequested();
                return true;
            case Qt::Key_Insert:
                m_subfolders->toggle();
                return true;
            default:
                break;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

Spinner::Spinner(QWidget *parent)
    : QWidget(parent)
{
    m_timer.setInterval(80);
    connect(&m_timer, &QTimer::timeout, this, [this] {
        m_angle = (m_angle + 30) % 360;
        update();
    });
    hide();
}

void Spinner::setSpinning(bool spinning)
{
    if (spinning == m_timer.isActive())
        return;
    if (spinning)
        m_timer.start();
    else
        m_timer.stop();
    setVisible(spinning);
}

QSize Spinner::sizeHint() const
{
    return {kGlyph + 4, kGlyph + 4};
}

void Spinner::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal size = kGlyph - 2;
    const QRectF box((width() - size) / 2.0, (height() - size) / 2.0, size, size);
    QColor ring = palette().color(QPalette::WindowText);
    ring.setAlphaF(0.3f);
    painter.setPen(QPen(ring, 2));
    painter.drawEllipse(box);
    painter.setPen(QPen(palette().color(QPalette::Highlight), 2, Qt::SolidLine, Qt::RoundCap));
    painter.drawArc(box, -m_angle * 16, 90 * 16);
}

void SearchRow::setChips(const QList<FilterChip> &chips)
{
    // With chips the field keeps its natural width and the room left goes to the chips;
    // without them the field may grow up to its maximum, as in task 035.
    m_layout->setStretchFactor(m_field, chips.isEmpty() ? 1 : 0);
    m_chips->setChips(chips);
}

} // namespace duo::app
