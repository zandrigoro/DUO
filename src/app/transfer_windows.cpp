#include "transfer_windows.h"

#include <QAbstractItemModel>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QTreeView>
#include <QVBoxLayout>

#include <algorithm>

#include "transfer_looks.h"
#include "transfer_texts.h"

namespace duo::app {

using core::ConflictListModel;

namespace {

constexpr int kCellPadding = 8;
constexpr int kBoxGap = 6; // between a check box of the header and its text

QPushButton *plainButton(const QString &text, QWidget *parent)
{
    auto *button = new QPushButton(text, parent);
    button->setAutoDefault(false);
    button->setDefault(false);
    return button;
}

QString relativeName(const QDir &from, const QString &path)
{
    const QString inside = from.relativeFilePath(path);
    return QDir::toNativeSeparators(inside.startsWith(QLatin1String("..")) ? path : inside);
}

} // namespace

// ---------------------------------------------------------------- TransferWindow

TransferWindow::TransferWindow(core::WindowLayoutState &state, const QString &key, const QSize &usual,
                               QWidget *parent)
    : QDialog(parent)
    , m_state(state)
    , m_key(key)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setModal(false);
    setSizeGripEnabled(false);
    const QSize kept = m_state.windowSize(m_key);
    resize(kept.isValid() ? kept : usual);
}

void TransferWindow::present()
{
    show();
    raise();
    activateWindow();
}

void TransferWindow::hideEvent(QHideEvent *event)
{
    m_state.setWindowSize(m_key, size());
    QDialog::hideEvent(event);
}

// ---------------------------------------------------------------- ConflictListWindow

namespace {

// The header: the three choices have a check box that marks or clears the whole column.
class ConflictHeader : public QHeaderView
{
public:
    explicit ConflictHeader(QWidget *parent)
        : QHeaderView(Qt::Horizontal, parent)
    {
        setSectionsClickable(true);
        setHighlightSections(false);
        setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    }

    int checkWidth(int column) const
    {
        return 2 * kCellPadding + kCheckBoxSide + kBoxGap
               + fontMetrics().horizontalAdvance(model()->headerData(column, Qt::Horizontal).toString()) + 4;
    }

protected:
    void paintSection(QPainter *painter, const QRect &rect, int column) const override
    {
        painter->fillRect(rect, palette().color(QPalette::Button));
        painter->fillRect(QRect(rect.left(), rect.bottom(), rect.width(), 1), TransferColors(palette()).track);
        QRect text = rect.adjusted(kCellPadding, 0, -kCellPadding, 0);
        if (const auto mark = ConflictListModel::markOf(column)) {
            const QRect box(text.left(), rect.center().y() - kCheckBoxSide / 2, kCheckBoxSide, kCheckBoxSide);
            paintCheckBox(painter, box, static_cast<const ConflictListModel *>(model())->allMarked(*mark), palette());
            text.setLeft(box.right() + 1 + kBoxGap);
        }
        painter->setPen(TransferColors(palette()).quiet);
        painter->drawText(text, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                          fontMetrics().elidedText(model()->headerData(column, Qt::Horizontal).toString(),
                                                   Qt::ElideRight, text.width()));
    }
};

// Paints every cell itself: 100,000 rows scroll without a style call per cell.
class ConflictDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto *model = static_cast<const ConflictListModel *>(index.model());
        const QPalette &palette = option.palette;
        const TransferColors colors(palette);
        QColor line = colors.track;
        line.setAlpha(150);
        painter->fillRect(QRect(option.rect.left(), option.rect.bottom(), option.rect.width(), 1), line);
        const QRect cell = option.rect.adjusted(kCellPadding, 0, -kCellPadding, 0);
        painter->setPen(palette.color(QPalette::Active, QPalette::Text));
        const core::TransferConflict *file = model->fileAt(index.row());
        if (const auto mark = ConflictListModel::markOf(index.column())) {
            if (!file)
                return;
            const QRect box(cell.left(), cell.center().y() - kCheckBoxSide / 2, kCheckBoxSide, kCheckBoxSide);
            paintCheckBox(painter, box, model->isMarked(index.row(), *mark), palette);
            if (option.state & QStyle::State_HasFocus) {
                painter->setPen(palette.color(QPalette::Active, QPalette::Accent));
                painter->setBrush(Qt::NoBrush);
                painter->drawRect(option.rect.adjusted(1, 1, -2, -2));
            }
        } else if (index.column() == ConflictListModel::NameColumn) {
            paintText(painter, cell, index.data().toString(), option.font, !file);
        } else if (file) {
            // The larger size and the later date in bold, each on its own.
            const bool incoming = index.column() == ConflictListModel::IncomingColumn;
            const core::ConflictSide &side = incoming ? file->incoming : file->existing;
            const core::ConflictSide &other = incoming ? file->existing : file->incoming;
            QRect rest = cell;
            rest.setLeft(paintText(painter, rest, TransferTexts::size(side.size), option.font, side.size > other.size));
            rest.setLeft(paintText(painter, rest, QStringLiteral(" · "), option.font, false));
            paintText(painter, rest, TransferTexts::dateTime(side.modifiedUtc), option.font,
                      side.modifiedUtc > other.modifiedUtc);
        }
    }

    bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &,
                     const QModelIndex &index) override
    {
        const auto mark = ConflictListModel::markOf(index.column());
        if (!mark)
            return false;
        const bool click = event->type() == QEvent::MouseButtonRelease
                           && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton;
        const bool space = event->type() == QEvent::KeyPress
                           && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Space;
        if (!click && !space)
            return false;
        static_cast<ConflictListModel *>(model)->toggle(index.row(), *mark);
        return true;
    }

private:
    // Returns where the text ends.
    static int paintText(QPainter *painter, const QRect &rect, const QString &text, QFont font, bool bold)
    {
        if (rect.width() <= 0)
            return rect.left();
        font.setBold(bold);
        painter->setFont(font);
        const QFontMetrics metrics = painter->fontMetrics();
        painter->drawText(rect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                          metrics.elidedText(text, Qt::ElideRight, rect.width()));
        return rect.left() + metrics.horizontalAdvance(text);
    }
};

} // namespace

ConflictListWindow::ConflictListWindow(core::WindowLayoutState &state, const core::TransferQuestion &question,
                                       const QList<core::KeepVersions> &marks, QWidget *parent)
    : TransferWindow(state, QStringLiteral("conflictList"), {900, 480}, parent)
{
    setWindowTitle(TransferTexts::conflictListTitle(question.files.size()));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 10, 14, 10);
    layout->setSpacing(10);

    auto *top = new QHBoxLayout;
    top->setSpacing(6);
    auto *filterLabel = new QLabel(tr("Filter by name"), this);
    top->addWidget(filterLabel);
    m_filter = new QLineEdit(this);
    m_filter->setFixedWidth(200);
    m_filter->setClearButtonEnabled(true);
    filterLabel->setBuddy(m_filter);
    top->addWidget(m_filter);
    top->addStretch(1);
    layout->addLayout(top);

    m_model = new ConflictListModel(question, marks, this);
    m_model->setHeaderTexts({tr("Name"), tr("New", "the version being copied"),
                             tr("Existing", "the version already there"), tr("Replace", "a column"),
                             tr("Skip", "a column"), tr("Both", "a column: keep both")});
    m_table = new QTableView(this);
    auto *header = new ConflictHeader(m_table);
    m_table->setHorizontalHeader(header);
    m_table->setModel(m_model);
    m_table->setItemDelegate(new ConflictDelegate(m_table));
    m_table->setShowGrid(false);
    m_table->setWordWrap(false);
    m_table->setTabKeyNavigation(false);
    m_table->setSelectionMode(QAbstractItemView::NoSelection); // only marks; the keyboard has a frame
    m_table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    m_table->verticalHeader()->setDefaultSectionSize(std::max(26, fontMetrics().height() + 10));
    header->setFixedHeight(std::max(28, fontMetrics().height() + 12));
    // The name takes what is left; a version fits its longest text in bold.
    QFont bold = font();
    bold.setBold(true);
    const int version = QFontMetrics(bold).horizontalAdvance(
                            TransferTexts::size(qint64(1023) * 1024 * 1024) + QStringLiteral(" · ")
                            + TransferTexts::dateTime(QDateTime(QDate(2028, 12, 28), QTime(22, 48))))
                        + 2 * kCellPadding;
    header->setMinimumSectionSize(60);
    header->setSectionResizeMode(ConflictListModel::NameColumn, QHeaderView::Stretch);
    for (const int column : {ConflictListModel::IncomingColumn, ConflictListModel::ExistingColumn})
        m_table->setColumnWidth(column, version);
    for (const int column : {ConflictListModel::ReplaceColumn, ConflictListModel::SkipColumn, ConflictListModel::BothColumn})
        m_table->setColumnWidth(column, header->checkWidth(column));
    layout->addWidget(m_table, 1);

    auto *bottom = new QHBoxLayout;
    bottom->setSpacing(8);
    m_footer = new QLabel(this);
    m_footer->setTextFormat(Qt::PlainText);
    QPalette quiet = m_footer->palette();
    quiet.setColor(QPalette::WindowText, TransferColors(palette()).quiet);
    m_footer->setPalette(quiet);
    bottom->addWidget(m_footer, 1);
    QPushButton *cancel = plainButton(tr("Cancel"), this);
    bottom->addWidget(cancel);
    m_done = plainButton(tr("Done", "the list of files"), this);
    bottom->addWidget(m_done);
    layout->addLayout(bottom);

    connect(m_filter, &QLineEdit::textChanged, m_model, &ConflictListModel::setFilter);
    connect(header, &QHeaderView::sectionClicked, this, [this](int column) {
        if (const auto mark = ConflictListModel::markOf(column))
            m_model->toggleAll(*mark);
    });
    connect(m_model, &ConflictListModel::marksChanged, this, &ConflictListWindow::showCounts);
    connect(cancel, &QPushButton::clicked, this, &QWidget::close);
    connect(m_done, &QPushButton::clicked, this, [this] {
        emit marksChosen(m_model->marks());
        close();
    });
    showCounts();
    m_filter->setFocus();
}

QString ConflictListWindow::footerText() const
{
    return m_footer->text();
}

void ConflictListWindow::showCounts()
{
    m_footer->setText(TransferTexts::conflictListFooter(m_model->counts(), m_model->fileCount()));
    m_table->horizontalHeader()->viewport()->update();
}

// ---------------------------------------------------------------- NewNamesWindow

namespace {

class NamesModel : public QAbstractListModel
{
public:
    struct Entry
    {
        QString name;
        QString path;
    };
    NamesModel(QList<Entry> entries, QObject *parent)
        : QAbstractListModel(parent)
        , m_entries(std::move(entries))
    {
    }
    int rowCount(const QModelIndex &parent = {}) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_entries.size());
    }
    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid())
            return {};
        if (role == Qt::DisplayRole)
            return m_entries.at(index.row()).name;
        return role == Qt::ToolTipRole ? QVariant(m_entries.at(index.row()).path) : QVariant();
    }

private:
    QList<Entry> m_entries;
};

} // namespace

NewNamesWindow::NewNamesWindow(core::WindowLayoutState &state, const core::TransferQuestion &question,
                               QWidget *parent)
    : TransferWindow(state, QStringLiteral("newNames"), {680, 360}, parent)
{
    QList<NamesModel::Entry> entries;
    int widest = 0;
    for (const core::ConflictFolder &folder : question.folders) {
        // From inside the folder; several folders: with the folder's own name.
        const QDir from(question.folders.size() > 1 ? QFileInfo(folder.source).absolutePath() : folder.source);
        for (const QString &path : folder.newPaths) {
            const QString name = folder.merged() ? relativeName(from, path) : QFileInfo(path).fileName();
            if (entries.size() < 500) // enough to choose the width of the columns
                widest = std::max(widest, fontMetrics().horizontalAdvance(name));
            entries.append({name, QDir::toNativeSeparators(path)});
        }
    }
    setWindowTitle(TransferTexts::newNamesTitle(entries.size()));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 10, 14, 10);
    m_list = new QListView(this);
    m_list->setFlow(QListView::LeftToRight);
    m_list->setWrapping(true);
    m_list->setResizeMode(QListView::Adjust);
    m_list->setLayoutMode(QListView::Batched);
    m_list->setUniformItemSizes(true);
    m_list->setTextElideMode(Qt::ElideMiddle);
    m_list->setGridSize({std::clamp(widest + 24, 140, 320), fontMetrics().height() + 8});
    m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_list->setModel(new NamesModel(std::move(entries), m_list));
    layout->addWidget(m_list);
}

// ---------------------------------------------------------------- DetailsWindow

namespace {

// Two levels: the groups that are not empty, and the names in each.
class DetailsModel : public QAbstractItemModel
{
public:
    DetailsModel(core::TransferTaskInfo task, const QColor &notDone, QObject *parent)
        : QAbstractItemModel(parent)
        , m_task(std::move(task))
        , m_notDone(notDone)
        , m_from(m_task.items.isEmpty() ? QString() : QFileInfo(m_task.items.first().source).absolutePath())
    {
        for (int g = 0; g < core::kResultGroupCount; ++g) {
            if (m_task.groups[size_t(g)].objects() > 0)
                m_groups << static_cast<core::ResultGroup>(g);
        }
        for (const core::TransferFailure &failure : std::as_const(m_task.failures)) {
            QString reason = TransferTexts::error(failure.kind);
            if (!failure.detail.isEmpty())
                reason += QStringLiteral(" (") + failure.detail.trimmed() + QLatin1Char(')');
            if (!failure.leftOver.isEmpty())
                reason += QStringLiteral(". ")
                          + TransferTexts::leftOver(QDir::toNativeSeparators(failure.leftOver));
            m_reasons.insert(failure.object(), reason);
        }
    }

    // The id of a name is its group's row + 1; a group has 0.
    QModelIndex index(int row, int column, const QModelIndex &parent = {}) const override
    {
        if (column != 0 || row < 0 || row >= rowCount(parent))
            return {};
        return createIndex(row, column, parent.isValid() ? quintptr(parent.row()) + 1 : quintptr(0));
    }
    QModelIndex parent(const QModelIndex &child) const override
    {
        if (!child.isValid() || child.internalId() == 0)
            return {};
        return createIndex(static_cast<int>(child.internalId()) - 1, 0, quintptr(0));
    }
    int rowCount(const QModelIndex &parent = {}) const override
    {
        if (!parent.isValid())
            return static_cast<int>(m_groups.size());
        return parent.internalId() == 0
                   ? static_cast<int>(m_task.group(m_groups.at(parent.row())).paths.size())
                   : 0;
    }
    int columnCount(const QModelIndex & = {}) const override { return 1; }
    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid())
            return {};
        if (index.internalId() == 0) {
            const core::ResultGroup group = m_groups.at(index.row());
            if (role == Qt::DisplayRole)
                return QString(TransferTexts::groupTitle(m_task, group) + QStringLiteral(": ")
                               + TransferTexts::count(m_task.group(group).objects()));
            if (role == Qt::ForegroundRole && !core::isDoneGroup(group))
                return m_notDone;
            return {};
        }
        const core::ResultGroup group = m_groups.at(static_cast<int>(index.internalId()) - 1);
        const QString &path = m_task.group(group).paths.at(index.row());
        if (role == Qt::ToolTipRole)
            return QDir::toNativeSeparators(path);
        if (role != Qt::DisplayRole)
            return {};
        // From the source folder on ("Фото/new-0.jpg"); the whole path in the tooltip.
        QString text = relativeName(m_from, path);
        if (group == core::ResultGroup::Failed && m_reasons.contains(path))
            text += QStringLiteral(" — ") + m_reasons.value(path);
        return text;
    }

private:
    core::TransferTaskInfo m_task;
    QColor m_notDone;
    QDir m_from;
    QList<core::ResultGroup> m_groups;
    QHash<QString, QString> m_reasons; // by path
};

} // namespace

namespace {

// Paints its own arrows: those of the Windows 11 style are font glyphs that DUO's thin
// title-bar fonts hide.
class DetailsTree : public QTreeView
{
public:
    using QTreeView::QTreeView;

protected:
    void drawBranches(QPainter *painter, const QRect &rect, const QModelIndex &index) const override
    {
        if (index.parent().isValid() || !model()->hasChildren(index))
            return;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(QPen(palette().color(QPalette::Text), 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const QPointF centre(rect.right() - indentation() / 2.0, rect.center().y() + 0.5);
        QPolygonF arrow{QPointF(-2, -4), QPointF(2, 0), QPointF(-2, 4)};
        if (isExpanded(index))
            arrow = QPolygonF{QPointF(-4, -2), QPointF(0, 2), QPointF(4, -2)};
        painter->drawPolyline(arrow.translated(centre));
        painter->restore();
    }
};

} // namespace

DetailsWindow::DetailsWindow(core::WindowLayoutState &state, const core::TransferTaskInfo &task, QWidget *parent)
    : TransferWindow(state, QStringLiteral("transferDetails"), {680, 360}, parent)
{
    setWindowTitle(TransferTexts::detailsLink());
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 10, 14, 10);
    layout->setSpacing(8);
    // Which task it is: more than one of these windows can be open.
    auto *head = new ElidedLabel(this);
    const TransferTexts::Row row = TransferTexts::row(task);
    head->setText(row.text);
    head->setToolTip(row.toolTip);
    layout->addWidget(head);
    m_tree = new DetailsTree(this);
    m_tree->setHeaderHidden(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->setExpandsOnDoubleClick(false);
    m_tree->setModel(new DetailsModel(task, TransferColors(palette()).notDone, m_tree));
    layout->addWidget(m_tree, 1);
    // One click anywhere on a group opens or closes it (its arrow does that by itself).
    connect(m_tree, &QTreeView::clicked, this, [this](const QModelIndex &index) {
        if (!index.parent().isValid())
            m_tree->setExpanded(index, !m_tree->isExpanded(index));
    });
}

ReasonsWindow::ReasonsWindow(core::WindowLayoutState &state, const QString &head, const QList<Group> &groups,
                             QWidget *parent)
    : TransferWindow(state, QStringLiteral("reasons"), {560, 300}, parent)
{
    setWindowTitle(TransferTexts::detailsLink());
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 10, 14, 10);
    layout->setSpacing(8);
    auto *label = new ElidedLabel(this);
    label->setText(head);
    label->setToolTip(head);
    layout->addWidget(label);
    m_tree = new DetailsTree(this);
    m_tree->setHeaderHidden(true);
    m_tree->setUniformRowHeights(true);
    m_tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tree->setExpandsOnDoubleClick(false);
    auto *model = new QStandardItemModel(m_tree);
    const QColor notDone = TransferColors(palette()).notDone;
    for (const Group &group : groups) {
        // The reasons are written to follow a colon: here each starts a line.
        QString reason = group.reason;
        if (!reason.isEmpty())
            reason[0] = reason[0].toUpper();
        auto *top = new QStandardItem(reason + QStringLiteral(": ") + TransferTexts::count(group.count));
        top->setForeground(notDone);
        for (const QString &path : group.paths) {
            auto *name = new QStandardItem(QFileInfo(path).fileName());
            name->setToolTip(QDir::toNativeSeparators(path));
            top->appendRow(name);
        }
        model->appendRow(top);
    }
    m_tree->setModel(model);
    layout->addWidget(m_tree, 1);
    connect(m_tree, &QTreeView::clicked, this, [this](const QModelIndex &index) {
        if (!index.parent().isValid())
            m_tree->setExpanded(index, !m_tree->isExpanded(index));
    });
}

} // namespace duo::app
