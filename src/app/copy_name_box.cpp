#include "copy_name_box.h"

#include <QEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

#include "duo/core/list/file_list_model.h"
#include "duo/core/transfers/transfer_names.h"
#include "transfer_looks.h"
#include "transfer_texts.h"

namespace duo::app {

namespace {

constexpr int kWidth = 420;
constexpr int kMargin = 8; // from the edges of the list

} // namespace

CopyNameBox::CopyNameBox(QWidget *area, const QString &source, const QString &name, bool isFolder, Check check)
    : QFrame(area)
    , m_source(source)
    , m_check(std::move(check))
{
    setObjectName(QStringLiteral("copyNameBox"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(8);
    auto *title = new QLabel(tr("Copy into the current folder"), this);
    title->setTextFormat(Qt::PlainText);
    title->setWordWrap(true);
    QFont bold = title->font();
    bold.setBold(true);
    title->setFont(bold);
    layout->addWidget(title);
    // A long name loses its middle, not the box its width.
    const QString original = QFileInfo(source).fileName();
    auto *text = new ElidedLabel(this);
    text->setText(TextToFit{.text = tr("New name for “%1”:").arg(original),
                            .names = {TransferTexts::quoted(original)}});
    layout->addWidget(text);
    m_edit = new QLineEdit(name, this);
    m_edit->setAccessibleName(tr("New name"));
    layout->addWidget(m_edit);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addStretch(1);
    m_cancel = new QPushButton(tr("Cancel"), this);
    m_copy = new QPushButton(tr("Copy"), this);
    m_copy->setDefault(true); // drawn as the main one; Enter is handled here
    for (QPushButton *button : {m_cancel, m_copy})
        buttons->addWidget(button);
    layout->addLayout(buttons);
    m_hint = new QLabel(this);
    m_hint->setTextFormat(Qt::PlainText);
    m_hint->setWordWrap(true);
    m_hint->setForegroundRole(QPalette::WindowText); // not the one that goes with the list's Base
    layout->addWidget(m_hint);

    connect(m_edit, &QLineEdit::textChanged, this, &CopyNameBox::check);
    connect(m_copy, &QPushButton::clicked, this, &CopyNameBox::submit);
    connect(m_cancel, &QPushButton::clicked, this, &CopyNameBox::cancelled);
    area->installEventFilter(this);
    this->check();
    show();
    raise();
    m_edit->setFocus(Qt::OtherFocusReason);
    m_edit->setSelection(0, static_cast<int>(core::splitFileName(name, isFolder).base.size()));
}

QString CopyNameBox::error() const
{
    return m_error;
}

void CopyNameBox::check()
{
    m_error = m_check(m_edit->text());
    const TransferColors colors(palette());
    QPalette hint = palette();
    hint.setColor(QPalette::WindowText, m_error.isEmpty() ? colors.quiet : colors.bad);
    m_hint->setPalette(hint);
    m_hint->setText(m_error.isEmpty() ? tr("Enter copies, Escape cancels.") : m_error);
    m_copy->setEnabled(m_error.isEmpty());
    place();
}

void CopyNameBox::submit()
{
    check(); // the name may have been taken meanwhile
    if (m_error.isEmpty())
        emit submitted(m_edit->text());
}

void CopyNameBox::place()
{
    const int width = std::clamp(parentWidget()->width() - 2 * kMargin, 1, kWidth);
    setGeometry(kMargin, kMargin, width, layout()->hasHeightForWidth() ? layout()->totalHeightForWidth(width)
                                                                      : layout()->totalSizeHint().height());
}

bool CopyNameBox::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize)
        place();
    return QFrame::eventFilter(watched, event);
}

void CopyNameBox::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        emit cancelled();
    } else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if (m_cancel->hasFocus())
            emit cancelled();
        else
            submit();
    }
    event->accept(); // nothing under the box gets a key
}

void CopyNameBox::mousePressEvent(QMouseEvent *event)
{
    event->accept();
}

void CopyNameBox::paintEvent(QPaintEvent *)
{
    paintCard(this, false);
}

} // namespace duo::app
