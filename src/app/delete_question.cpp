#include "delete_question.h"

#include <QAbstractButton>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QStyleOptionFocusRect>
#include <QVBoxLayout>

#include <algorithm>

#include "file_action_texts.h"
#include "navigation_keys.h"
#include "transfer_looks.h"

namespace duo::app {

namespace {

constexpr int kTextWidth = 380;

bool isEnter(const QKeyEvent &event)
{
    return event.key() == Qt::Key_Return || event.key() == Qt::Key_Enter;
}

// A check box with the tick painted by us (see paintCheckBox).
class CheckBox : public QAbstractButton
{
public:
    CheckBox(const QString &text, QWidget *parent)
        : QAbstractButton(parent)
    {
        setText(text);
        setCheckable(true);
        setFocusPolicy(Qt::StrongFocus);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override
    {
        return {kCheckBoxSide + kGap + fontMetrics().horizontalAdvance(text()) + 4,
                std::max(kCheckBoxSide, fontMetrics().height()) + 4};
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        paintCheckBox(&painter, QRect(1, (height() - kCheckBoxSide) / 2, kCheckBoxSide, kCheckBoxSide),
                      isChecked(), palette());
        const QRect words = rect().adjusted(kCheckBoxSide + kGap, 0, 0, 0);
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(words, Qt::AlignLeft | Qt::AlignVCenter, text());
        if (hasFocus()) {
            QStyleOptionFocusRect focus;
            focus.initFrom(this);
            focus.rect = words.adjusted(-2, 0, 0, 0);
            style()->drawPrimitive(QStyle::PE_FrameFocusRect, &focus, &painter, this);
        }
    }

private:
    static constexpr int kGap = 8;
};

} // namespace

DeleteQuestion::DeleteQuestion(const core::DeleteRequest &request, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(fileActionName(FileAction::DeleteForGood));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 14);
    layout->setSpacing(14);
    layout->setSizeConstraint(QLayout::SetFixedSize);

    auto *text = new QLabel(FileActionTexts::deleteQuestion(request), this);
    text->setTextFormat(Qt::RichText);
    text->setWordWrap(true);
    text->setFixedWidth(kTextWidth);
    layout->addWidget(text);
    m_again = new CheckBox(tr("Do not ask again"), this);
    layout->addWidget(m_again);
    m_again->setVisible(request.mayStopAsking);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    m_delete = new QPushButton(fileActionName(FileAction::DeleteForGood), this);
    m_cancel = new QPushButton(tr("Cancel"), this);
    for (QPushButton *button : {m_delete, m_cancel}) {
        button->setAutoDefault(false);
        button->setDefault(false);
        button->installEventFilter(this);
        buttons->addWidget(button);
    }
    m_again->installEventFilter(this);
    layout->addLayout(buttons);
    connect(m_delete, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_cancel, &QPushButton::clicked, this, &QDialog::reject);

    // The keyboard starts on no button, so a key pressed too long answers nothing.
    setFocusPolicy(Qt::StrongFocus);
    setFocus();
}

bool DeleteQuestion::doNotAskAgain() const
{
    return m_again->isChecked();
}

bool DeleteQuestion::eventFilter(QObject *watched, QEvent *event)
{
    // Some desktops press the focused button with Enter too.
    if (event->type() == QEvent::KeyPress && isEnter(*static_cast<QKeyEvent *>(event)))
        return true;
    return QDialog::eventFilter(watched, event);
}

void DeleteQuestion::keyPressEvent(QKeyEvent *event)
{
    if (isEnter(*event)) {
        event->accept();
        return;
    }
    QDialog::keyPressEvent(event);
}

} // namespace duo::app
