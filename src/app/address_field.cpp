#include "address_field.h"

#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>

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
}

void AddressField::setPath(const QString &path)
{
    m_path = path;
    if (!hasFocus()) {
        setText(path);
        setCursorPosition(0);
    }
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

void AddressField::focusOutEvent(QFocusEvent *event)
{
    QLineEdit::focusOutEvent(event);
    // A menu over the field or another window does not end the edit; another widget does.
    if (event->reason() != Qt::PopupFocusReason && event->reason() != Qt::ActiveWindowFocusReason)
        restorePath();
}

} // namespace duo::app
