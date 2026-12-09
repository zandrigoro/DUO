#include "transfers_panel.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDir>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "transfer_attention.h"
#include "transfer_looks.h"
#include "transfer_windows.h"

namespace duo::app {

namespace {

constexpr int kUsualHeight = 260; // the list without a card: at most this,
constexpr int kWindowShare = 45;  // or this percent of the window
// The columns of a row (the mockup): what | objects and route | bytes | percent | button.
constexpr int kKindWidth = 110;
constexpr int kBytesWidth = 150;
constexpr int kPercentWidth = 48;
constexpr int kButtonWidth = 110;
constexpr int kColumnGap = 12;
constexpr int kLineHeight = 28;
constexpr int kBarHeight = 3;
constexpr int kChoiceWidth = 170;
constexpr int kChoiceHeight = 24;

QString link(const QString &target, const QString &text)
{
    return QStringLiteral("<a href=\"%1\">%2</a>").arg(target, text.toHtmlEscaped());
}

void setTextColor(QWidget *widget, const QColor &color)
{
    QPalette palette = widget->palette();
    palette.setColor(QPalette::WindowText, color);
    widget->setPalette(palette);
}

QString questionKey(const core::TransferTaskInfo &task)
{
    return QString::number(task.question->files.size()) + QLatin1Char('|') + task.question->files.first().source;
}

int heightFor(const QLayout *layout, int width)
{
    return layout->hasHeightForWidth() ? layout->totalHeightForWidth(width) : layout->totalSizeHint().height();
}

} // namespace

// ---------------------------------------------------------------- QuestionCard

QuestionCard::QuestionCard(QWidget *parent)
    : QFrame(parent)
{
    // A click on the card gives it the keyboard (Escape); it never takes it by itself.
    setFocusPolicy(Qt::ClickFocus);
    connect(qApp, &QApplication::focusChanged, this, [this] { update(); });
}

void QuestionCard::setTask(const core::TransferTaskInfo &task, bool newQuestion)
{
    m_task = task;
    if (!newQuestion)
        return; // the same question: what is on screen stays
    m_marks.clear();
    build();
}

void QuestionCard::setMarks(const QList<core::KeepVersions> &marks)
{
    m_marks = marks;
    build();
}

void QuestionCard::changeEvent(QEvent *event)
{
    QFrame::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && m_task.question)
        build(); // the theme changed: the texts have its colours
}

QLabel *QuestionCard::textLabel(const QString &html, bool bold)
{
    auto *label = new QLabel(html, this);
    label->setTextFormat(Qt::RichText);
    label->setWordWrap(true);
    label->setMinimumWidth(1);
    if (bold) {
        QFont font = label->font();
        font.setWeight(QFont::DemiBold);
        label->setFont(font);
    }
    return label;
}

void QuestionCard::build()
{
    delete layout();
    qDeleteAll(findChildren<QWidget *>(Qt::FindDirectChildrenOnly));
    m_buttons.clear();
    m_card = TransferTexts::card(m_task, m_marks);
    const TransferColors colors(palette());

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 10, 14, 10);
    layout->setSpacing(8);
    layout->addWidget(textLabel(m_card.title.toHtmlEscaped(), true));
    if (m_card.oneFile)
        addVersions(layout);

    if (!m_card.facts.isEmpty()) {
        auto *facts = new QVBoxLayout;
        facts->setSpacing(3);
        layout->addLayout(facts);
        for (const TransferTexts::Fact &fact : std::as_const(m_card.facts)) {
            using Link = TransferTexts::Fact::Link;
            const QString count = fact.link == Link::None
                                      ? QStringLiteral("<b>%1</b>").arg(fact.count.toHtmlEscaped())
                                      : link(QStringLiteral("list"), fact.count);
            QLabel *label = textLabel(count + QLatin1Char(' ') + fact.text.toHtmlEscaped());
            facts->addWidget(label);
            if (fact.link == Link::None)
                continue;
            label->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
            connect(label, &QLabel::linkActivated, this,
                    fact.link == Link::Conflicts ? &QuestionCard::conflictsWanted : &QuestionCard::newNamesWanted);
        }
    }

    layout->addWidget(textLabel(m_card.question.toHtmlEscaped(), true));

    // One button per choice, with what it does next to it, in numbers.
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(4);
    grid->setColumnStretch(1, 1);
    const QString forGood = TransferTexts::forGood().toHtmlEscaped();
    const QString strong = QStringLiteral("<b style=\"color:%1\">%2</b>").arg(colors.forGood.name(), forGood);
    int row = 0;
    int width = kChoiceWidth;
    for (const TransferTexts::Choice &choice : std::as_const(m_card.choices)) {
        auto *button = new QPushButton(choice.button, this);
        // No default: a conflict has no safe answer (design, principle 3).
        button->setAutoDefault(false);
        button->setDefault(false);
        button->setStyleSheet(QStringLiteral("text-align: left; padding-left: 10px"));
        width = std::max(width, button->sizeHint().width());
        m_buttons.insert(int(choice.outcome), button);
        connect(button, &QPushButton::clicked, this, [this, outcome = choice.outcome] {
            emit answered(core::ConflictAnswer::all(outcome, m_marks));
        });
        grid->addWidget(button, row, 0);
        grid->addWidget(textLabel(choice.text.toHtmlEscaped().replace(forGood, strong)), row, 1);
        ++row;
    }
    for (QPushButton *button : std::as_const(m_buttons))
        button->setFixedSize(width, std::max(kChoiceHeight, button->fontMetrics().height() + 8));
    layout->addLayout(grid);

    QLabel *note = textLabel(m_card.note.toHtmlEscaped());
    setTextColor(note, colors.quiet);
    layout->addWidget(note);
    emit heightChanged();
}

// Facts, not adjectives: the larger and the later value in bold.
void QuestionCard::addVersions(QVBoxLayout *layout)
{
    const core::TransferConflict &file = m_task.question->files.first();
    const core::ConflictSide &in = file.incoming;
    const core::ConflictSide &there = file.existing;
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(16);
    grid->setVerticalSpacing(4);
    const auto cell = [this, grid](int row, int column, const QString &text, bool bold) {
        auto *label = new QLabel(text, this);
        label->setTextFormat(Qt::PlainText);
        QFont font = label->font();
        font.setBold(bold);
        label->setFont(font);
        grid->addWidget(label, row, column);
        return label;
    };
    const QColor quiet = TransferColors(palette()).quiet;
    setTextColor(cell(0, 1, tr("Size"), false), quiet);
    setTextColor(cell(0, 2, tr("Modified"), false), quiet);
    cell(1, 0, tr("New", "one version of a file"), false)->setToolTip(QDir::toNativeSeparators(file.source));
    cell(1, 1, TransferTexts::size(in.size), in.size > there.size);
    cell(1, 2, TransferTexts::dateTime(in.modifiedUtc), in.modifiedUtc > there.modifiedUtc);
    cell(2, 0, tr("Existing", "one version of a file"), false)
        ->setToolTip(QDir::toNativeSeparators(file.targetPath));
    cell(2, 1, TransferTexts::size(there.size), there.size > in.size);
    cell(2, 2, TransferTexts::dateTime(there.modifiedUtc), there.modifiedUtc > in.modifiedUtc);
    grid->setColumnMinimumWidth(0, 150);
    grid->setColumnMinimumWidth(1, 90);
    grid->setColumnStretch(3, 1);
    layout->addLayout(grid);
}

void QuestionCard::keyPressEvent(QKeyEvent *event)
{
    if (event->modifiers() == Qt::NoModifier || event->modifiers() == Qt::KeypadModifier) {
        switch (event->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            return; // no default answer (design, principle 3)
        case Qt::Key_Escape:
            emit cancelTask();
            return;
        default:
            break;
        }
    }
    QFrame::keyPressEvent(event);
}

void QuestionCard::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QPalette &pal = palette();
    const bool focused = hasFocus() || isAncestorOf(QApplication::focusWidget());
    const bool dark = pal.color(QPalette::Window).lightness() < 128;
    QColor line = dark ? QColor(0x4a, 0x4a, 0x4a) : QColor(0xc4, 0xc4, 0xc4);
    if (focused)
        line = pal.color(QPalette::Active, QPalette::Accent);
    painter.setPen(QPen(line, 1));
    painter.setBrush(dark ? pal.color(QPalette::Window).lighter(125) : QColor(Qt::white));
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
}

// ---------------------------------------------------------------- TransferBar

TransferBar::TransferBar(QWidget *parent)
    : QWidget(parent)
{
    setFixedHeight(kBarHeight);
}

void TransferBar::set(int percent, core::TransferState state, bool failures)
{
    if (percent == m_percent && state == m_state && failures == m_failures)
        return;
    m_percent = percent;
    m_state = state;
    m_failures = failures;
    update();
}

void TransferBar::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const TransferColors colors(palette());
    painter.fillRect(rect(), colors.track);
    QColor color = colors.running;
    if (core::isFinishedTransferState(m_state))
        color = m_failures || m_state == core::TransferState::Failed ? colors.failed : colors.done;
    painter.fillRect(QRect(0, 0, width() * m_percent / 100, height()), color);
}

// ---------------------------------------------------------------- TransferRow

TransferRow::TransferRow(core::TransferQueue &queue, quint64 id, QWidget *parent)
    : QWidget(parent)
    , m_queue(queue)
    , m_id(id)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    auto *line = new QHBoxLayout;
    line->setSpacing(kColumnGap);
    m_kind = new ElidedLabel(this);
    QFont bold = font();
    bold.setBold(true);
    m_kind->setFont(bold);
    int kindWidth = kKindWidth;
    for (const QString &kind : TransferTexts::rowKinds())
        kindWidth = std::max(kindWidth, QFontMetrics(bold).horizontalAdvance(kind) + 2);
    m_kind->setFixedSize(kindWidth, std::max(kLineHeight, fontMetrics().height() + 12));
    line->addWidget(m_kind);

    auto *what = new QHBoxLayout;
    what->setSpacing(0);
    m_what = new ElidedLabel(this);
    what->addWidget(m_what);
    m_details = new QLabel(this);
    m_details->setTextFormat(Qt::RichText);
    m_details->setText(QStringLiteral("&nbsp;· ") + link(QStringLiteral("details"), TransferTexts::detailsLink()));
    m_details->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    m_details->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    m_details->hide();
    what->addWidget(m_details);
    what->addStretch(1);
    line->addLayout(what, 1);

    // Right aligned in its column, whatever its length.
    const auto numbers = [this, line](int width) {
        auto *cell = new QWidget(this);
        cell->setFixedWidth(width);
        auto *inner = new QHBoxLayout(cell);
        inner->setContentsMargins(0, 0, 0, 0);
        inner->addStretch(1);
        auto *label = new ElidedLabel(cell);
        inner->addWidget(label);
        line->addWidget(cell);
        return label;
    };
    m_bytes = numbers(kBytesWidth);
    m_bytesCell = m_bytes->parentWidget();
    m_percent = numbers(kPercentWidth);
    m_percentCell = m_percent->parentWidget();

    const int lineHeight = std::max(kLineHeight, fontMetrics().height() + 12);
    auto *action = new QWidget(this);
    action->setFixedSize(kButtonWidth, lineHeight);
    auto *actionLayout = new QHBoxLayout(action);
    actionLayout->setContentsMargins(0, 0, 0, 0);
    actionLayout->addStretch(1);
    m_action = new QPushButton(action);
    m_action->setFocusPolicy(Qt::TabFocus);
    m_action->setAutoDefault(false);
    m_action->setFixedHeight(lineHeight);
    actionLayout->addWidget(m_action);
    line->addWidget(action);
    layout->addLayout(line);
    m_actionCell = action;

    m_bar = new TransferBar(this);
    layout->addWidget(m_bar);

    m_card = new QuestionCard(this);
    m_card->hide();
    layout->addWidget(m_card);

    connect(m_details, &QLabel::linkActivated, this, &TransferRow::detailsWanted);
    connect(m_action, &QPushButton::clicked, this, [this] {
        if (core::isActiveTransferState(m_info.state))
            m_queue.cancel(m_id);
        else if (m_info.state == core::TransferState::Failed)
            m_queue.retry(m_id);
        else
            m_queue.retryFailed(m_id);
    });
    connect(m_card, &QuestionCard::answered, this, [this](const core::ConflictAnswer &answer) {
        if (!m_queue.answer(m_id, answer))
            return;
        m_answered = true; // the card closes at once, not at the queue's next news
        m_card->hide();
        emit heightChanged();
    });
    connect(m_card, &QuestionCard::cancelTask, this, [this] { m_queue.cancel(m_id); });
    connect(m_card, &QuestionCard::heightChanged, this, &TransferRow::heightChanged);
}

bool TransferRow::needsDecision() const
{
    return transferNeedsDecision(m_info) && !m_answered;
}

void TransferRow::setInfo(const core::TransferTaskInfo &info)
{
    m_info = info;
    showInfo();
    if (!transferNeedsDecision(info)) {
        m_questionKey.clear();
        m_answered = false;
        m_card->hide();
        return;
    }
    if (m_answered)
        return;
    const QString key = questionKey(info);
    const bool newQuestion = key != m_questionKey;
    m_questionKey = key;
    m_card->setTask(info, newQuestion);
    m_card->show();
}

void TransferRow::showInfo()
{
    using core::TransferState;
    using Tone = TransferTexts::Row::Tone;
    const TransferTexts::Row row = TransferTexts::row(m_info);
    const TransferColors colors(palette());
    m_kind->setText(row.kind);
    m_kind->setColor(row.tone == Tone::Bad ? colors.bad : QColor());
    m_what->setText(row.what, row.tail);
    m_what->setToolTip(row.toolTip);
    m_what->setColor(row.tone == Tone::Bad ? colors.bad : row.tone == Tone::Quiet ? colors.quiet : QColor());
    m_details->setVisible(row.details);
    m_bytes->setText(row.bytes);
    m_bytes->setColor(colors.quiet);
    m_percent->setText(row.percent);
    m_percent->setColor(colors.quiet);

    int percent = std::max(0, TransferTexts::percent(m_info));
    if (m_info.state == TransferState::Done)
        percent = 100;
    else if (m_info.state == TransferState::Failed || m_info.state == TransferState::Queued)
        percent = 0;
    m_bar->set(percent, m_info.state, !m_info.failures.isEmpty());

    // Unavailable actions are hidden, not greyed (SPEC).
    const bool active = core::isActiveTransferState(m_info.state);
    m_action->setText(active ? tr("Cancel") : tr("Retry"));
    const bool action = active || m_info.canRetry();
    m_action->setVisible(action);
    // The text goes on over the empty columns next to it; the others keep their places.
    m_bytesCell->setVisible(!row.bytes.isEmpty());
    m_percentCell->setVisible(!row.bytes.isEmpty() || !row.percent.isEmpty());
    m_actionCell->setVisible(action || !m_percentCell->isHidden());
}

void TransferRow::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && m_card)
        showInfo();
}

void TransferRow::contextMenuEvent(QContextMenuEvent *event)
{
    using core::TransferState;
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (m_info.state == TransferState::Running)
        menu->addAction(tr("Pause"), this, [this] { m_queue.pause(m_id); });
    if (m_info.state == TransferState::Paused)
        menu->addAction(tr("Resume"), this, [this] { m_queue.resume(m_id); });
    if (m_info.state == TransferState::Queued)
        menu->addAction(tr("Move up in the queue"), this, [this] { m_queue.moveUp(m_id); });
    if (m_info.canRetry())
        menu->addAction(m_action->text(), m_action, &QPushButton::click);
    if (!m_info.problem || m_info.problem->kind != core::TransferProblem::Kind::TargetMissing)
        menu->addAction(tr("Show the folder"), this, [this] { emit showFolder(m_info.targetFolder); });
    if (core::isActiveTransferState(m_info.state)) {
        menu->addSeparator();
        menu->addAction(tr("Cancel"), this, [this] { m_queue.cancel(m_id); });
        if (m_queue.activeTaskCount() >= 2)
            menu->addAction(tr("Cancel all"), &m_queue, &core::TransferQueue::cancelAll);
    }
    if (menu->isEmpty())
        delete menu;
    else
        menu->popup(event->globalPos());
}

// ---------------------------------------------------------------- HideChevron

HideChevron::HideChevron(QWidget *parent)
    : QAbstractButton(parent)
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setAttribute(Qt::WA_Hover);
}

QSize HideChevron::sizeHint() const
{
    return {32, kLineHeight};
}

void HideChevron::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QPalette &pal = palette();
    painter.setPen(QPen(hasFocus() ? pal.color(QPalette::Active, QPalette::Accent) : TransferColors(pal).track, 1));
    painter.setBrush(underMouse() || isDown() ? pal.color(QPalette::Midlight) : pal.color(QPalette::Button));
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
    const qreal arm = std::min(width(), height()) * 0.2;
    const QPointF centre = QRectF(rect()).center() + QPointF(0, arm * 0.2);
    painter.setPen(QPen(pal.color(QPalette::WindowText), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const QPointF points[] = {centre + QPointF(-arm, -arm * 0.5), centre + QPointF(0, arm * 0.5),
                              centre + QPointF(arm, -arm * 0.5)};
    painter.drawPolyline(points, 3);
}

// ---------------------------------------------------------------- TransfersPanel

TransfersPanel::TransfersPanel(core::TransferQueue &queue, core::WindowLayoutState &state, QWidget *parent)
    : QFrame(parent)
    , m_queue(queue)
    , m_state(state)
{
    setFrameShape(QFrame::NoFrame);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(12, 8, 12, 8);
    layout->setSpacing(kColumnGap);
    setFocusPolicy(Qt::ClickFocus); // Escape works after a click on the panel

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setMaximumWidth(kColumnWidth);
    auto *content = new QWidget(m_scroll);
    m_rowsLayout = new QVBoxLayout(content);
    m_rowsLayout->setContentsMargins(0, 0, 0, 0);
    m_rowsLayout->setSpacing(8);
    m_scroll->setWidget(content);
    layout->addWidget(m_scroll, 1);
    layout->addStretch(0);

    m_hide = new HideChevron(this);
    m_hide->setToolTip(tr("Hide the panel"));
    m_hide->setAccessibleName(tr("Hide the panel"));
    layout->addWidget(m_hide, 0, Qt::AlignTop);
    connect(m_hide, &QAbstractButton::clicked, this, [this] {
        hide();
        emit hiddenByUser();
    });
}

void TransfersPanel::keyPressEvent(QKeyEvent *event)
{
    // Escape that nothing inside took (the card takes it as "cancel the task").
    if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier) {
        hide();
        emit hiddenByUser();
        return;
    }
    QFrame::keyPressEvent(event);
}

void TransfersPanel::showEvent(QShowEvent *event)
{
    QFrame::showEvent(event);
    // The room there is follows the window height.
    window()->removeEventFilter(this);
    window()->installEventFilter(this);
    fitHeight();
}

void TransfersPanel::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);
    if (event->size().width() != event->oldSize().width())
        fitHeight(); // the texts of the card wrap in another place
}

bool TransfersPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == window() && event->type() == QEvent::Resize && isVisible())
        fitHeight();
    return QFrame::eventFilter(watched, event);
}

QList<TransferRow *> TransfersPanel::rows() const
{
    QList<TransferRow *> rows;
    for (int i = 0; i < m_rowsLayout->count(); ++i) {
        if (auto *row = qobject_cast<TransferRow *>(m_rowsLayout->itemAt(i)->widget()))
            rows << row;
    }
    return rows;
}

TransferRow *TransfersPanel::decisionRow() const
{
    const QList<TransferRow *> all = rows();
    const auto found =
        std::find_if(all.begin(), all.end(), [](const TransferRow *row) { return row->needsDecision(); });
    return found == all.end() ? nullptr : *found;
}

int TransfersPanel::columnWidth() const
{
    const QMargins margins = layout()->contentsMargins();
    return std::min(kColumnWidth, width() - margins.left() - margins.right() - kColumnGap
                                      - m_hide->sizeHint().width());
}

int TransfersPanel::contentHeight() const
{
    const QMargins margins = layout()->contentsMargins();
    return margins.top() + margins.bottom()
           + std::max(heightFor(m_scroll->widget()->layout(), columnWidth()), m_hide->sizeHint().height());
}

void TransfersPanel::fitHeight()
{
    // A hidden panel does not have its real width yet; a height from a wrong one would stay in
    // the layout. showEvent() comes back here.
    if (!isVisible())
        return;
    m_scroll->widget()->layout()->activate();
    int most = std::max(kUsualHeight, window()->height() * kWindowShare / 100);
    if (TransferRow *decision = decisionRow()) { // a card is shown whole, with its row
        const QMargins margins = layout()->contentsMargins();
        most = std::max(most, margins.top() + margins.bottom() + heightFor(decision->layout(), columnWidth()));
    }
    // Never more than the window has besides the smallest panes.
    if (const QWidget *parent = parentWidget(); parent && parent->layout()) {
        const int others = parent->layout()->minimumSize().height() - minimumHeight();
        most = std::max(2 * kLineHeight, std::min(most, parent->height() - others));
    }
    const int height = std::min(contentHeight(), most);
    if (height != this->height() || minimumHeight() != height)
        setFixedHeight(height);
}

void TransfersPanel::scrollToTask(quint64 id)
{
    // After the layout has placed the rows.
    QTimer::singleShot(0, this, [this, id] {
        if (TransferRow *target = m_rows.value(id)) {
            fitHeight();
            m_scroll->widget()->layout()->activate();
            if (target->height() > m_scroll->viewport()->height())
                m_scroll->verticalScrollBar()->setValue(target->y()); // from its first line
            else
                m_scroll->ensureWidgetVisible(target, 0, 0);
        }
    });
}

TransferRow *TransfersPanel::addRow(quint64 id)
{
    auto *row = new TransferRow(m_queue, id, m_scroll->widget());
    connect(row, &TransferRow::showFolder, this, &TransfersPanel::showFolder);
    connect(row, &TransferRow::detailsWanted, this, [this, id] { openDetails(id); });
    connect(row->card(), &QuestionCard::conflictsWanted, this, [this, id] { openConflictList(id); });
    connect(row->card(), &QuestionCard::newNamesWanted, this, [this, id] { openNewNames(id); });
    connect(row, &TransferRow::heightChanged, this, [this] {
        closeAnsweredWindows();
        QTimer::singleShot(0, this, &TransfersPanel::fitHeight); // after the card's layout has settled
    });
    m_rows.insert(id, row);
    return row;
}

void TransfersPanel::refreshFromQueue()
{
    const QList<core::TransferTaskInfo> tasks = m_queue.tasks();
    QSet<quint64> present;
    int position = 0;
    for (const core::TransferTaskInfo &task : tasks) {
        if (!transferIsListed(task))
            continue;
        present.insert(task.id);
        TransferRow *row = m_rows.value(task.id);
        if (!row)
            row = addRow(task.id);
        if (m_rowsLayout->indexOf(row) != position) {
            m_rowsLayout->removeWidget(row);
            m_rowsLayout->insertWidget(position, row);
        }
        row->setInfo(task);
        ++position;
    }
    for (auto it = m_rows.begin(); it != m_rows.end();) {
        if (!present.contains(it.key())) {
            m_rowsLayout->removeWidget(it.value());
            it.value()->hide();
            it.value()->deleteLater();
            it = m_rows.erase(it);
        } else {
            ++it;
        }
    }
    closeAnsweredWindows();
    // Nothing left to show: no empty panel (020-fix-7).
    if (present.isEmpty() && isVisible()) {
        hide();
        emit hiddenAsEmpty();
    }
    fitHeight();

    // A new decision comes into view by itself (with two or more tasks it can be lower down).
    const TransferRow *decision = decisionRow();
    const QString shown = decision ? QString::number(decision->id()) + QLatin1Char('|') + questionKey(decision->info())
                                   : QString();
    if (shown != m_decisionShown) {
        m_decisionShown = shown;
        if (decision)
            scrollToTask(decision->id());
    }
}

// ---- The windows

namespace {

// A closed window is deleted a moment later: it does not count any more.
bool isOpen(const QWidget *window)
{
    return window && window->isVisible();
}

} // namespace

void TransfersPanel::openConflictList(quint64 id)
{
    const TransferRow *row = m_rows.value(id);
    if (!row || !row->needsDecision())
        return;
    QPointer<ConflictListWindow> &list = m_conflictLists[id];
    if (!isOpen(list)) {
        list = new ConflictListWindow(m_state, *row->info().question, row->card()->marks(), window());
        connect(list, &ConflictListWindow::marksChosen, this, [this, id](const QList<core::KeepVersions> &marks) {
            if (TransferRow *target = m_rows.value(id); target && target->needsDecision())
                target->card()->setMarks(marks);
        });
    }
    list->present();
}

void TransfersPanel::openNewNames(quint64 id)
{
    const TransferRow *row = m_rows.value(id);
    if (!row || !row->needsDecision())
        return;
    QPointer<NewNamesWindow> &names = m_newNames[id];
    if (!isOpen(names))
        names = new NewNamesWindow(m_state, *row->info().question, window());
    names->present();
}

void TransfersPanel::openDetails(quint64 id)
{
    const TransferRow *row = m_rows.value(id);
    if (!row || !TransferTexts::hasDetails(row->info()))
        return;
    QPointer<DetailsWindow> &details = m_detailWindows[id];
    if (!isOpen(details))
        details = new DetailsWindow(m_state, row->info(), window());
    details->present();
}

ConflictListWindow *TransfersPanel::conflictList(quint64 id) const
{
    const auto window = m_conflictLists.value(id);
    return isOpen(window) ? window.data() : nullptr;
}

NewNamesWindow *TransfersPanel::newNames(quint64 id) const
{
    const auto window = m_newNames.value(id);
    return isOpen(window) ? window.data() : nullptr;
}

DetailsWindow *TransfersPanel::details(quint64 id) const
{
    const auto window = m_detailWindows.value(id);
    return isOpen(window) ? window.data() : nullptr;
}

// The question is answered or its task is gone: its lists have nothing to decide any more.
void TransfersPanel::closeAnsweredWindows()
{
    const auto closeOld = [this](auto &windows) {
        for (auto it = windows.begin(); it != windows.end();) {
            const TransferRow *row = m_rows.value(it.key());
            if (it.value() && row && row->needsDecision()) {
                ++it;
                continue;
            }
            if (it.value())
                it.value()->close();
            it = windows.erase(it);
        }
    };
    closeOld(m_conflictLists);
    closeOld(m_newNames);
    // "Подробиці" of a task that is tried again would show the old result.
    for (auto it = m_detailWindows.begin(); it != m_detailWindows.end();) {
        const TransferRow *row = m_rows.value(it.key());
        const bool again = row && core::isActiveTransferState(row->info().state);
        if (it.value() && again)
            it.value()->close();
        it = it.value() && !again ? std::next(it) : m_detailWindows.erase(it);
    }
}

} // namespace duo::app
