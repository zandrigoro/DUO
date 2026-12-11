#include "search_row.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QSignalBlocker>

namespace duo::app {

namespace {

constexpr int kGlyph = 12; // logical pixels, as the other buttons of the pane

} // namespace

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
    m_subfolders->setToolTip(tr("Look in all subfolders too (Ins in the field)"));
    layout->addWidget(m_subfolders);
    layout->addStretch(1); // the place of "Filters" (task 036)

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

} // namespace duo::app
