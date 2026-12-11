#include "quit_question.h"

#include <QKeyEvent>
#include <QLabel>
#include <QVBoxLayout>

#include "transfer_looks.h"
#include "transfer_texts.h"
#include "transfers_panel.h"

namespace duo::app {

namespace {

constexpr int kWidth = 460;

} // namespace

QuitQuestion::QuitQuestion(const QString &text, QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("quitQuestion"));
    setWindowTitle(QStringLiteral("DUO"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 14, 18, 14);
    layout->setSpacing(10);
    layout->setSizeConstraint(QLayout::SetFixedSize);

    auto *title = new QLabel(text, this);
    title->setTextFormat(Qt::PlainText);
    title->setWordWrap(true);
    title->setFixedWidth(kWidth);
    title->setFont(strongFont(title->font()));
    layout->addWidget(title);

    auto *choices = new QVBoxLayout;
    choices->setSpacing(6);
    m_stop = new ChoiceButton(TransferTexts::stopAndClose(), TransferTexts::stopAndCloseText().toHtmlEscaped(), this);
    m_keep = new ChoiceButton(TransferTexts::doNotClose(), TransferTexts::doNotCloseText().toHtmlEscaped(), this);
    for (QPushButton *button : {m_stop, m_keep}) {
        static_cast<ChoiceButton *>(button)->setCompact(false);
        button->setFixedWidth(kWidth);
        choices->addWidget(button);
    }
    layout->addLayout(choices);
    connect(m_stop, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_keep, &QPushButton::clicked, this, &QDialog::reject);
    m_keep->setDefault(true);
    m_keep->setFocus();
}

void QuitQuestion::keyPressEvent(QKeyEvent *event)
{
    // Enter on any button but "Stop and close" keeps DUO open, as Escape does.
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !m_stop->hasFocus()) {
        reject();
        return;
    }
    QDialog::keyPressEvent(event);
}

} // namespace duo::app
