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
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "transfer_attention.h"
#include "transfer_line.h"
#include "transfer_looks.h"
#include "transfer_windows.h"

namespace duo::app {

namespace {

constexpr int kUsualHeight = 260; // the list without a card: at most this,
constexpr int kWindowShare = 45;  // or this percent of the window
constexpr int kLineHeight = 28;
constexpr int kBarHeight = 3;
constexpr int kChoiceNameWidth = 150;
constexpr int kCompactBelow = 640; // a window lower than this has cards with small margins

void setTextColor(QWidget *widget, const QColor &color)
{
    QPalette palette = widget->palette();
    palette.setColor(QPalette::WindowText, color);
    widget->setPalette(palette);
}

int heightFor(const QLayout *layout, int width)
{
    return layout->hasHeightForWidth() ? layout->totalHeightForWidth(width) : layout->totalSizeHint().height();
}

} // namespace

void retryTransfer(core::TransferQueue &queue, quint64 id)
{
    const std::optional<core::TransferTaskInfo> task = queue.task(id);
    if (task && task->state == core::TransferState::Failed)
        queue.retry(id);
    else if (task)
        queue.retryFailed(id);
}

void showTransferMenu(core::TransferQueue &queue, const core::TransferTaskInfo &task, QWidget *parent,
                      const QPoint &globalPosition, const std::function<void(const QString &)> &showFolder)
{
    using core::TransferState;
    const quint64 id = task.id;
    auto *menu = new QMenu(parent);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (task.state == TransferState::Running)
        menu->addAction(TransfersPanel::tr("Pause"), &queue, [&queue, id] { queue.pause(id); });
    if (task.state == TransferState::Paused)
        menu->addAction(TransfersPanel::tr("Resume"), &queue, [&queue, id] { queue.resume(id); });
    if (task.state == TransferState::Queued)
        menu->addAction(TransfersPanel::tr("Move up in the queue"), &queue, [&queue, id] { queue.moveUp(id); });
    if (task.canRetry())
        menu->addAction(TransferTexts::retryLink(), &queue, [&queue, id] { retryTransfer(queue, id); });
    if (task.hasFailed())
        menu->addAction(TransferTexts::closeLink(), &queue, [&queue, id] { queue.remove(id); });
    if (!task.problem || task.problem->kind != core::TransferProblem::Kind::TargetMissing)
        menu->addAction(TransfersPanel::tr("Show the folder"), parent,
                        [showFolder, folder = task.targetFolder] { showFolder(folder); });
    if (core::isActiveTransferState(task.state)) {
        menu->addSeparator();
        menu->addAction(TransfersPanel::tr("Cancel"), &queue, [&queue, id] { queue.cancel(id); });
        if (queue.activeTaskCount() >= 2)
            menu->addAction(TransfersPanel::tr("Cancel all"), &queue, &core::TransferQueue::cancelAll);
    }
    if (menu->isEmpty())
        delete menu;
    else
        menu->popup(globalPosition);
}

// ---------------------------------------------------------------- ChoiceButton

ChoiceButton::ChoiceButton(const QString &name, const QString &html, QWidget *parent)
    : QPushButton(parent)
{
    // No default: a conflict has no safe answer (design, principle 3).
    setAutoDefault(false);
    setDefault(false);
    setAttribute(Qt::WA_Hover);
    QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
    auto *layout = new QHBoxLayout(this);
    layout->setSpacing(12);
    auto *label = new QLabel(name, this);
    QFont strong = label->font();
    strong.setWeight(QFont::DemiBold);
    label->setFont(strong);
    label->setFixedWidth(std::max(kChoiceNameWidth, QFontMetrics(strong).horizontalAdvance(name) + 2));
    auto *text = new QLabel(html, this);
    text->setTextFormat(Qt::RichText);
    text->setWordWrap(true);
    text->setMinimumWidth(1);
    layout->addWidget(label);
    layout->addWidget(text, 1);
    // The whole button is one target: hover, press and click go to it.
    for (QLabel *part : {label, text})
        part->setAttribute(Qt::WA_TransparentForMouseEvents);
    QString plain = html;
    static const QRegularExpression tags(QStringLiteral("<[^>]*>"));
    setAccessibleName(name);
    setAccessibleDescription(plain.remove(tags));
    setCompact(false);
}

void ChoiceButton::setCompact(bool compact)
{
    const int margin = compact ? 3 : 7;
    layout()->setContentsMargins(12, margin, 12, margin);
    updateGeometry();
}

int ChoiceButton::heightForWidth(int width) const
{
    return layout()->totalHeightForWidth(width);
}

QSize ChoiceButton::sizeHint() const
{
    return {400, layout()->totalHeightForWidth(400)};
}

QSize ChoiceButton::minimumSizeHint() const
{
    return {1, fontMetrics().height()};
}

void ChoiceButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const TransferColors colors(palette());
    const bool hot = underMouse() || isDown();
    painter.setPen(QPen(hot || hasFocus() ? colors.choiceHotLine : colors.choiceLine, 1));
    painter.setBrush(isDown() ? colors.choiceHot.darker(106) : hot ? colors.choiceHot : colors.choice);
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
}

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
                                      : transferLink(fact.count);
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

    auto *choices = new QVBoxLayout;
    m_choices = choices;
    const QString forGood = TransferTexts::forGood().toHtmlEscaped();
    const QString strong = QStringLiteral("<b style=\"color:%1\">%2</b>").arg(colors.forGood.name(), forGood);
    for (const TransferTexts::Choice &choice : std::as_const(m_card.choices)) {
        auto *button =
            new ChoiceButton(choice.button, choice.text.toHtmlEscaped().replace(forGood, strong), this);
        m_buttons.insert(int(choice.outcome), button);
        connect(button, &QPushButton::clicked, this, [this, outcome = choice.outcome] {
            emit answered(core::ConflictAnswer::all(outcome, m_marks));
        });
        choices->addWidget(button);
    }
    layout->addLayout(choices);

    QLabel *note = textLabel(m_card.note.toHtmlEscaped());
    setTextColor(note, colors.quiet);
    layout->addWidget(note);
    applyCompact();
    emit heightChanged();
}

void QuestionCard::setCompact(bool compact)
{
    if (compact == m_compact)
        return;
    m_compact = compact;
    if (!layout())
        return;
    applyCompact();
    // From the inside out, so that the panel measures the new heights at once.
    for (const QPushButton *button : std::as_const(m_buttons))
        button->layout()->activate();
    layout()->activate();
}

void QuestionCard::applyCompact()
{
    layout()->setContentsMargins(18, m_compact ? 6 : 14, 18, m_compact ? 6 : 14);
    layout()->setSpacing(m_compact ? 6 : 10);
    m_choices->setSpacing(m_compact ? 4 : 6);
    for (QPushButton *button : std::as_const(m_buttons))
        static_cast<ChoiceButton *>(button)->setCompact(m_compact);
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
    paintCard(this, hasFocus() || isAncestorOf(QApplication::focusWidget()));
}

// ---------------------------------------------------------------- TransferBar

TransferBar::TransferBar(QWidget *parent)
    : QWidget(parent)
{
    setFixedHeight(kBarHeight);
}

void TransferBar::set(int percent, bool failed)
{
    if (percent == m_percent && failed == m_failed)
        return;
    m_percent = percent;
    m_failed = failed;
    update();
}

void TransferBar::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const TransferColors colors(palette());
    painter.fillRect(rect(), colors.track);
    painter.fillRect(QRect(0, 0, width() * m_percent / 100, height()), m_failed ? colors.failed : colors.running);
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

    m_line = new TransferLine(std::max(kLineHeight, fontMetrics().height() + 12), this);
    layout->addWidget(m_line);

    m_bar = new TransferBar(this);
    layout->addWidget(m_bar);

    m_card = new QuestionCard(this);
    m_card->hide();
    layout->addWidget(m_card);

    connect(m_line, &TransferLine::detailsWanted, this, &TransferRow::detailsWanted);
    connect(m_line, &TransferLine::cancelClicked, this, [this] { m_queue.cancel(m_id); });
    connect(m_line, &TransferLine::retryClicked, this, [this] { retryTransfer(m_queue, m_id); });
    connect(m_line, &TransferLine::closeClicked, this, [this] { m_queue.remove(m_id); });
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
    const bool active = core::isActiveTransferState(info.state);
    const TransferTexts::Row row = TransferTexts::row(info);
    if (active)
        m_line->setAtWork(row);
    else
        m_line->setFinished(row, info.canRetry()); // unavailable actions are hidden, not greyed (SPEC)
    int percent = std::max(0, TransferTexts::percent(info));
    if (info.state == core::TransferState::Done)
        percent = 100;
    else if (info.state == core::TransferState::Queued)
        percent = 0;
    m_bar->set(percent, info.hasFailed());
    // Nothing was started: no line that would speak of progress (task 024).
    m_bar->setVisible(active || info.doneObjects() > 0 || !info.failures.isEmpty());

    if (!transferNeedsDecision(info)) {
        m_questionKey.clear();
        m_answered = false;
        m_card->hide();
        return;
    }
    if (m_answered)
        return;
    const QString key = transferQuestionKey(info);
    const bool newQuestion = key != m_questionKey;
    m_questionKey = key;
    m_card->setTask(info, newQuestion);
    m_card->show();
}

void TransferRow::contextMenuEvent(QContextMenuEvent *event)
{
    showTransferMenu(m_queue, m_info, this, event->globalPos(),
                     [this](const QString &folder) { emit showFolder(folder); });
}

// ---------------------------------------------------------------- TransfersPanel

TransfersPanel::TransfersPanel(core::TransferQueue &queue, core::WindowLayoutState &state, QWidget *parent)
    : QFrame(parent)
    , m_queue(queue)
    , m_state(state)
{
    setFrameShape(QFrame::NoFrame);
    auto *layout = new QHBoxLayout(this);
    // The column ends where that of the status bar does; the scroll bar stands right of it.
    layout->setContentsMargins(TransferLine::kLeftMargin, 10,
                               TransferLine::kRightMargin - style()->pixelMetric(QStyle::PM_ScrollBarExtent), 10);
    layout->setSpacing(0);
    setFocusPolicy(Qt::ClickFocus); // Escape works after a click on the panel

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setMaximumWidth(TransferLine::kMaximumWidth + style()->pixelMetric(QStyle::PM_ScrollBarExtent));
    auto *content = new QWidget(m_scroll);
    m_rowsLayout = new QVBoxLayout(content);
    m_rowsLayout->setContentsMargins(0, 0, 0, 0);
    m_rowsLayout->setSpacing(8);
    m_scroll->setWidget(content);
    layout->addWidget(m_scroll, 1);
    layout->addStretch(0);
}

void TransfersPanel::toggle()
{
    m_panelState.toggle();
    refreshFromQueue(); // a closed panel may let go of rows
}

void TransfersPanel::setResultShown(quint64 task)
{
    m_panelState.setResultShown(task);
    refreshFromQueue();
}

void TransfersPanel::followState()
{
    const bool open = m_panelState.isOpen();
    if (open != !isHidden()) {
        // show() of a widget in the layout does not take the keyboard from the panes.
        setVisible(open);
        if (open)
            scrollToTask(m_panelState.questionTask());
    }
    emit stateChanged();
}

void TransfersPanel::keyPressEvent(QKeyEvent *event)
{
    // Escape that nothing inside took (the card takes it as "cancel the task").
    if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier && isOpen()) {
        toggle();
        return;
    }
    QFrame::keyPressEvent(event);
}

void TransfersPanel::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(QRect(0, 0, width(), 1), TransferColors(palette()).track);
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
    return std::min(TransferLine::kMaximumWidth, width() - TransferLine::kLeftMargin - TransferLine::kRightMargin);
}

int TransfersPanel::contentHeight() const
{
    const QMargins margins = layout()->contentsMargins();
    return margins.top() + margins.bottom()
           + heightFor(m_scroll->widget()->layout(), columnWidth() + m_rowsLayout->contentsMargins().right());
}

void TransfersPanel::fitHeight()
{
    // A hidden panel does not have its real width yet; a height from a wrong one would stay in
    // the layout. showEvent() comes back here.
    if (!isVisible())
        return;
    const bool compact = window()->height() < kCompactBelow;
    layout()->setContentsMargins(layout()->contentsMargins().left(), compact ? 6 : 10, layout()->contentsMargins().right(),
                                 compact ? 6 : 10);
    for (TransferRow *row : std::as_const(m_rows)) {
        row->card()->setCompact(compact);
        row->layout()->activate();
    }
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
    // With or without a scroll bar the rows keep their width.
    const bool takesRoom = height < contentHeight() && !style()->styleHint(QStyle::SH_ScrollBar_Transient, nullptr, this);
    m_rowsLayout->setContentsMargins(0, 0, takesRoom ? 0 : style()->pixelMetric(QStyle::PM_ScrollBarExtent), 0);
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
    m_panelState.update(tasks);
    const QSet<quint64> present(m_panelState.rows().begin(), m_panelState.rows().end());
    int position = 0;
    for (const quint64 id : m_panelState.rows()) {
        const core::TransferTaskInfo &task =
            *std::find_if(tasks.begin(), tasks.end(), [id](const core::TransferTaskInfo &t) { return t.id == id; });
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
    followState();
    fitHeight();

    // A new decision comes into view by itself (with two or more tasks it can be lower down).
    const TransferRow *decision = decisionRow();
    const QString shown = decision ? transferQuestionKey(decision->info()) : QString();
    if (shown != m_decisionShown) {
        m_decisionShown = shown;
        if (decision)
            scrollToTask(decision->id());
    }
}

// ---- The windows

namespace {

// A closed window is deleted a moment later: it does not count any more.
bool isWindowOpen(const QWidget *window)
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
    if (!isWindowOpen(list)) {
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
    if (!isWindowOpen(names))
        names = new NewNamesWindow(m_state, *row->info().question, window());
    names->present();
}

void TransfersPanel::openDetails(quint64 id)
{
    const std::optional<core::TransferTaskInfo> task = m_queue.task(id); // it may have no row
    if (!task || !TransferTexts::hasDetails(*task))
        return;
    QPointer<DetailsWindow> &details = m_detailWindows[id];
    if (!isWindowOpen(details))
        details = new DetailsWindow(m_state, *task, window());
    details->present();
}

ConflictListWindow *TransfersPanel::conflictList(quint64 id) const
{
    const auto window = m_conflictLists.value(id);
    return isWindowOpen(window) ? window.data() : nullptr;
}

NewNamesWindow *TransfersPanel::newNames(quint64 id) const
{
    const auto window = m_newNames.value(id);
    return isWindowOpen(window) ? window.data() : nullptr;
}

DetailsWindow *TransfersPanel::details(quint64 id) const
{
    const auto window = m_detailWindows.value(id);
    return isWindowOpen(window) ? window.data() : nullptr;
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
