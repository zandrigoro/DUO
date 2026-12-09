#include "address_field.h"

#include <QDir>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QStyle>
#include <QStyleOptionFrame>

#include "segment_bar.h"

namespace duo::app {

AddressField::AddressField(QWidget *parent)
    : QLineEdit(parent)
{
    setMinimumWidth(1); // long paths must not widen the pane
    // The message floats over the pane under the field, so nothing moves when it is shown.
    m_error = new QLabel(parent ? parent : this);
    m_error->setObjectName(QStringLiteral("addressError"));
    m_error->setForegroundRole(QPalette::ToolTipText);
    m_error->setBackgroundRole(QPalette::ToolTipBase);
    m_error->setAutoFillBackground(true);
    m_error->setFrameShape(QFrame::Box);
    m_error->setMargin(3);
    m_error->hide();

    // A sibling laid over the field, not a child: a press on a child that takes no focus would
    // give the focus to the field (Qt gives it to the nearest parent that takes clicks), which
    // would switch to edit mode on every click on a segment.
    m_segments = new SegmentBar(parent ? parent : this);
    m_segments->setObjectName(QStringLiteral("addressSegments"));
    connect(m_segments, &SegmentBar::emptyPressed, this, [this] {
        setFocus(Qt::MouseFocusReason);
        selectAll();
    });
    connect(m_segments, &SegmentBar::hiddenCountChanged, this, &AddressField::updateToolTip);
    m_segments->hide();
    m_segments->raise(); // over the field (its widgets created later do not overlap it)
}

void AddressField::updateToolTip()
{
    // The real path, always while the segments are shown ("C: › Users › AZ" is C:\Users\AZ;
    // 020-fix-6), none in edit mode. On the field and on the segments laid over it (a sibling:
    // it does not pass the tooltip on to the field). The « button and the segments have no
    // tooltip of their own.
    const QString tip = !m_segments->isHidden() ? QDir::toNativeSeparators(m_path) : QString();
    if (toolTip() != tip)
        setToolTip(tip);
    if (m_segments->toolTip() != tip)
        m_segments->setToolTip(tip);
}

void AddressField::setSegments(const QStringList &names)
{
    m_segments->setNames(names);
    updateSegmentsLook();
}

bool AddressField::isShowingSegments() const
{
    return m_segments->isVisible();
}

void AddressField::updateSegmentsLook()
{
    // Inside the frame, over the text.
    QStyleOptionFrame option;
    initStyleOption(&option);
    const QRect inner = style()->subElementRect(QStyle::SE_LineEditContents, &option, this);
    const QRect area = inner.isValid() ? inner : rect();
    QWidget *host = m_segments->parentWidget();
    const QRect geometry =
        host == this ? area : QRect(mapTo(host, area.topLeft()), area.size());
    if (m_segments->geometry() != geometry)
        m_segments->setGeometry(geometry);
    m_segments->setVisible(!hasFocus() && m_segments->count() > 0);
    updateToolTip();
}

void AddressField::setPath(const QString &path)
{
    m_path = path;
    if (!hasFocus()) {
        setText(path);
        setCursorPosition(0);
    }
    updateToolTip();
}

void AddressField::startEditing()
{
    setFocus(Qt::ShortcutFocusReason);
    selectAll();
}

void AddressField::restorePath()
{
    hideError();
    setText(m_path);
    setCursorPosition(0);
}

void AddressField::showError(const QString &message)
{
    m_error->setText(message);
    m_error->adjustSize();
    QWidget *host = m_error->parentWidget();
    m_error->move(host == this ? QPoint(0, height()) : mapTo(host, QPoint(0, height() + 1)));
    m_error->raise();
    m_error->show();
}

bool AddressField::isErrorShown() const
{
    return m_error->isVisible();
}

void AddressField::hideError()
{
    m_error->hide();
}

void AddressField::mousePressEvent(QMouseEvent *event)
{
    // The first click selects the whole path (edit mode); later clicks place the cursor.
    if (!hasFocus() && event->button() == Qt::LeftButton) {
        setFocus(Qt::MouseFocusReason);
        selectAll();
        event->accept();
        return;
    }
    QLineEdit::mousePressEvent(event);
}

void AddressField::keyPressEvent(QKeyEvent *event)
{
    hideError(); // the message goes away on the next key
    switch (event->key()) {
    case Qt::Key_Escape:
        restorePath();
        emit cancelled();
        event->accept();
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        emit submitted(text());
        event->accept();
        return;
    default:
        break;
    }
    QLineEdit::keyPressEvent(event);
}

void AddressField::focusInEvent(QFocusEvent *event)
{
    QLineEdit::focusInEvent(event);
    m_segments->hide(); // edit mode
    updateToolTip();
}

void AddressField::focusOutEvent(QFocusEvent *event)
{
    QLineEdit::focusOutEvent(event);
    // A menu over the field or another window does not end the edit; another widget does.
    if (event->reason() != Qt::PopupFocusReason && event->reason() != Qt::ActiveWindowFocusReason) {
        restorePath();
        updateSegmentsLook();
    }
}

void AddressField::resizeEvent(QResizeEvent *event)
{
    QLineEdit::resizeEvent(event);
    updateSegmentsLook();
}

void AddressField::moveEvent(QMoveEvent *event)
{
    QLineEdit::moveEvent(event);
    updateSegmentsLook();
}

} // namespace duo::app
