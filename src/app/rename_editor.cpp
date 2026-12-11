#include "rename_editor.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QApplication>
#include <QFocusEvent>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QScrollBar>
#include <QStyle>
#include <QStyleOptionFrame>
#include <QTreeView>

#include <algorithm>

#include "duo/core/list/file_list_model.h"
#include "transfer_looks.h"

namespace duo::app {

namespace {

constexpr int kLineEditMargin = 2; // QLineEdit's own, before the text
constexpr int kMinimumWidth = 120;

} // namespace

RenameEditor::RenameEditor(QAbstractItemView *view, const QModelIndex &index, const QString &name,
                           bool isFolder, bool centred, NameRect nameRect, Check check, Select select)
    : QLineEdit(view->viewport())
    , m_view(view)
    , m_index(index)
    , m_name(name)
    , m_centred(centred)
    , m_nameRect(std::move(nameRect))
    , m_check(std::move(check))
{
    setUp(name, isFolder, select);
}

RenameEditor::RenameEditor(QAbstractItemView *view, QWidget *row, const QString &name, NameRect nameRect,
                           Check check)
    : QLineEdit(row)
    , m_view(view)
    , m_row(row)
    , m_name(name)
    , m_centred(false)
    , m_nameRect(std::move(nameRect))
    , m_check(std::move(check))
{
    setUp(name, false, Select::Base);
}

void RenameEditor::setUp(const QString &name, bool isFolder, Select select)
{
    QAbstractItemView *view = m_view;
    setObjectName(QStringLiteral("renameEditor"));
    setFrame(false); // our own thin one: the style's needs more height than a row has
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);
    setFont(view->font());
    setText(name);

    // In the placeholder row, over the rows below it: a child of the view, not of the row.
    m_error = new QLabel(m_row ? static_cast<QWidget *>(view) : view->viewport());
    m_error->setObjectName(QStringLiteral("renameError"));
    m_error->setAutoFillBackground(true);
    m_error->setBackgroundRole(QPalette::Base);
    m_error->setForegroundRole(QPalette::WindowText); // not the one that goes with Base
    m_error->setFrameShape(QFrame::StyledPanel);
    m_error->setMargin(2);
    m_error->setTextFormat(Qt::PlainText);
    m_error->hide();

    connect(this, &QLineEdit::textChanged, this, [this](const QString &text) {
        showError(text == m_name ? QString() : m_check(text));
        place();
    });
    // Follows its item.
    connect(view->verticalScrollBar(), &QScrollBar::valueChanged, this, &RenameEditor::place);
    connect(view->horizontalScrollBar(), &QScrollBar::valueChanged, this, &RenameEditor::place);
    const QAbstractItemModel *model = view->model();
    const auto later = [this] { // the view has not laid out the new rows yet
        QMetaObject::invokeMethod(this, &RenameEditor::place, Qt::QueuedConnection);
    };
    connect(model, &QAbstractItemModel::rowsInserted, this, later);
    connect(model, &QAbstractItemModel::rowsRemoved, this, later);
    connect(model, &QAbstractItemModel::layoutChanged, this, later);
    connect(model, &QAbstractItemModel::modelReset, this, &RenameEditor::finish);
    if (auto *table = qobject_cast<QTreeView *>(view))
        connect(table->header(), &QHeaderView::sectionResized, this, later);
    qApp->installEventFilter(this);

    place();
    show();
    raise();
    setFocus(Qt::OtherFocusReason);
    const core::SplitName split = core::splitFileName(name, isFolder);
    if (select == Select::Extension && !split.ext.isEmpty()) {
        // As the "Ext" column: the part after the last dot ("archive.tar.gz": "gz").
        const int start = static_cast<int>(name.size() - split.ext.size());
        setSelection(start, static_cast<int>(split.ext.size()));
    } else if (select == Select::Extension && !isFolder) {
        deselect();
        setCursorPosition(static_cast<int>(name.size()));
    } else {
        // The name without its extension; the whole name of a folder.
        setSelection(0, static_cast<int>(split.base.size()));
    }
}

QString RenameEditor::error() const
{
    return m_error->isHidden() ? QString() : m_error->text();
}

void RenameEditor::showError(const QString &text)
{
    if (text.isEmpty()) {
        m_error->hide();
    } else {
        QPalette colors = palette();
        colors.setColor(QPalette::WindowText, TransferColors(palette()).bad);
        m_error->setPalette(colors);
        m_error->setText(text);
        m_error->show();
        m_error->raise();
        place();
    }
    update(); // the border
}

void RenameEditor::place()
{
    if (m_finished)
        return;
    if (!m_view || (m_row ? m_row.isNull() : !m_index.isValid())) {
        finish();
        return;
    }
    const QRect area = m_row ? m_row->rect() : m_view->viewport()->rect();
    const QRect name = m_nameRect(m_index);
    const QFontMetrics metrics = fontMetrics();
    // Where the style and QLineEdit start the text: over the first letter of the drawn name.
    QStyleOptionFrame option;
    initStyleOption(&option);
    option.rect = QRect(0, 0, kMinimumWidth, std::max(name.height(), metrics.height() + 2));
    const int before =
        std::max(0, style()->subElementRect(QStyle::SE_LineEditContents, &option, this).left()) + kLineEditMargin;
    const int text = metrics.horizontalAdvance(this->text()) + 2 * before + 4;
    const int width = std::min(std::max({kMinimumWidth, name.width(), text}),
                               std::max(kMinimumWidth, area.width() - 4));
    const int height = option.rect.height();
    int x = m_centred ? name.center().x() - width / 2 : name.left() - before;
    x = std::clamp(x, 0, std::max(0, area.width() - width));
    setGeometry(x, name.top(), width, height);

    if (m_error->isHidden())
        return;
    m_error->setWordWrap(false);
    QSize size = m_error->sizeHint();
    if (size.width() > area.width()) { // a narrow pane
        m_error->setWordWrap(true);
        size = QSize(area.width(), m_error->heightForWidth(area.width()));
    }
    if (m_row) { // under the placeholder row, over the rows
        const QRect under = m_view->rect();
        const QPoint at = m_row->mapTo(m_view.data(), QPoint(x, this->height()));
        const int left = std::clamp(at.x(), 0, std::max(0, under.width() - size.width()));
        m_error->setGeometry(QRect(QPoint(left, at.y()), size));
        m_error->raise();
        return;
    }
    const int left = std::clamp(x, 0, std::max(0, area.width() - size.width()));
    const bool below = y() + this->height() + size.height() <= area.height();
    m_error->setGeometry(QRect(QPoint(left, below ? y() + this->height() : y() - size.height()), size));
}

void RenameEditor::finish()
{
    if (m_finished)
        return;
    m_finished = true;
    qApp->removeEventFilter(this);
    const bool hadFocus = hasFocus();
    m_error->hide();
    m_error->deleteLater();
    if (hadFocus && m_view)
        m_view->setFocus(Qt::OtherFocusReason);
    hide();
    deleteLater();
    emit finished();
}

void RenameEditor::leave()
{
    if (!m_finished)
        emit left(text());
}

bool RenameEditor::eventFilter(QObject *watched, QEvent *event)
{
    if (m_finished)
        return false;
    if (event->type() == QEvent::Resize && m_view && (watched == m_view->viewport() || (m_row && watched == m_row))) {
        QMetaObject::invokeMethod(this, &RenameEditor::place, Qt::QueuedConnection);
    } else if (event->type() == QEvent::MouseButtonPress && watched != this && watched != m_error
               && watched->isWidgetType() && static_cast<QWidget *>(watched)->window() == window()) {
        // Not every widget takes the keyboard when it is clicked. The click does its own job.
        leave();
    }
    return false;
}

void RenameEditor::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        // Asked again: what the system refused a moment ago may work now.
        if (text() == m_name || m_check(text()).isEmpty())
            emit submitted(text());
    } else if (event->key() == Qt::Key_Escape) {
        finish();
    } else {
        QLineEdit::keyPressEvent(event);
    }
    event->accept(); // the list under the editor gets no key
}

void RenameEditor::focusOutEvent(QFocusEvent *event)
{
    QLineEdit::focusOutEvent(event);
    if (event->reason() != Qt::PopupFocusReason && event->reason() != Qt::ActiveWindowFocusReason)
        leave();
}

void RenameEditor::paintEvent(QPaintEvent *event)
{
    QLineEdit::paintEvent(event);
    QPainter painter(this);
    painter.setPen(error().isEmpty() ? palette().color(QPalette::Highlight)
                                     : TransferColors(palette()).bad);
    painter.drawRect(rect().adjusted(0, 0, -1, -1));
}

} // namespace duo::app
