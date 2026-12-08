#include "transfers_panel.h"

#include <QCheckBox>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QTextDocument>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

#include "transfer_texts.h"

namespace duo::app {

namespace {

constexpr int kPanelHeight = 260;      // the usual most: room for about two rows
constexpr int kWindowShare = 45;       // percent of the window height the panel may take
constexpr int kReasonsLines = 5;       // more reasons scroll

QString sideText(const core::ConflictSide &side, bool larger, bool newer)
{
    QStringList parts;
    if (side.isFolder) {
        parts << TransferTexts::tr("folder");
    } else if (side.size) {
        const QString size = TransferTexts::size(*side.size).toHtmlEscaped();
        parts << (larger ? QStringLiteral("<b>%1</b>").arg(size) : size);
    }
    if (side.modifiedUtc.isValid()) {
        const QString date =
            QLocale::system().toString(side.modifiedUtc.toLocalTime(), QLocale::ShortFormat).toHtmlEscaped();
        parts << (newer ? QStringLiteral("<b>%1</b>").arg(date) : date);
    }
    return parts.join(QStringLiteral(" · "));
}

QLabel *smallLabel(QWidget *parent)
{
    auto *label = new QLabel(parent);
    label->setTextFormat(Qt::PlainText);
    label->setMinimumWidth(1);
    QPalette palette = label->palette();
    palette.setColor(QPalette::WindowText, palette.color(QPalette::PlaceholderText));
    label->setPalette(palette);
    return label;
}

} // namespace

// ---------------------------------------------------------------- TransferRow

TransferRow::TransferRow(core::TransferQueue &queue, quint64 id, QWidget *parent)
    : QFrame(parent)
    , m_queue(queue)
    , m_id(id)
{
    setFrameShape(QFrame::StyledPanel);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->setSpacing(3);

    auto *top = new QHBoxLayout;
    top->setSpacing(4);
    m_title = new QLabel(this);
    m_title->setTextFormat(Qt::PlainText);
    m_title->setMinimumWidth(1);
    QFont bold = m_title->font();
    bold.setBold(true);
    m_title->setFont(bold);
    top->addWidget(m_title, 1);
    m_up = addButton(top, tr("Up"));
    m_pause = addButton(top, tr("Pause"));
    m_retry = addButton(top, tr("Retry"));
    m_show = addButton(top, tr("Show"));
    m_cancel = addButton(top, tr("Cancel"));
    layout->addLayout(top);

    m_bar = new QProgressBar(this);
    m_bar->setTextVisible(false);
    m_bar->setFixedHeight(6);
    m_bar->setRange(0, 100);
    layout->addWidget(m_bar);

    m_progress = new QLabel(this);
    m_progress->setTextFormat(Qt::PlainText);
    m_progress->setMinimumWidth(1);
    layout->addWidget(m_progress);
    m_current = smallLabel(this);
    layout->addWidget(m_current);

    m_failedRow = new QWidget(this);
    auto *failed = new QHBoxLayout(m_failedRow);
    failed->setContentsMargins(0, 0, 0, 0);
    m_failed = new QLabel(m_failedRow);
    m_failed->setTextFormat(Qt::PlainText);
    failed->addWidget(m_failed);
    m_reasonsButton = addButton(failed, tr("Show reasons"));
    m_reasonsButton->setCheckable(true);
    QPushButton *retryFailed = addButton(failed, tr("Retry failed"));
    failed->addStretch(1);
    layout->addWidget(m_failedRow);
    m_reasons = new QPlainTextEdit(this);
    m_reasons->setReadOnly(true);
    m_reasons->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_reasons->hide();
    layout->addWidget(m_reasons);

    m_conflictBox = new QWidget(this);
    m_conflictBox->hide();
    layout->addWidget(m_conflictBox);

    connect(m_up, &QPushButton::clicked, this, [this] { m_queue.moveUp(m_id); });
    connect(m_pause, &QPushButton::clicked, this, [this] {
        if (m_info.state == core::TransferState::Paused)
            m_queue.resume(m_id);
        else
            m_queue.pause(m_id);
    });
    connect(m_retry, &QPushButton::clicked, this, [this] { m_queue.retry(m_id); });
    connect(m_show, &QPushButton::clicked, this, [this] { emit showFolder(m_info.targetFolder); });
    connect(m_cancel, &QPushButton::clicked, this, [this] { m_queue.cancel(m_id); });
    connect(retryFailed, &QPushButton::clicked, this, [this] { m_queue.retryFailed(m_id); });
    connect(m_reasonsButton, &QPushButton::toggled, this, [this](bool open) {
        m_reasons->setVisible(open);
        m_reasonsButton->setText(open ? tr("Hide reasons") : tr("Show reasons"));
    });
}

bool TransferRow::needsDecision() const
{
    return m_info.state == core::TransferState::DecisionNeeded && m_info.conflict.has_value();
}

bool TransferRow::hasProblem() const
{
    return m_info.state == core::TransferState::Failed
           || (core::isFinishedTransferState(m_info.state) && !m_info.failures.isEmpty());
}

QPushButton *TransferRow::addButton(QLayout *layout, const QString &text)
{
    auto *button = new QPushButton(text, this);
    button->setFocusPolicy(Qt::TabFocus);
    layout->addWidget(button);
    return button;
}

void TransferRow::setInfo(const core::TransferTaskInfo &info)
{
    using core::TransferState;
    m_info = info;
    const TransferState state = info.state;
    const bool active = core::isActiveTransferState(state);

    m_title->setText(TransferTexts::title(info));
    m_title->setToolTip(m_title->text());
    m_progress->setText(TransferTexts::progress(info));

    const int percent = TransferTexts::percent(info);
    m_bar->setVisible(active);
    if (percent < 0) {
        m_bar->setRange(0, 0); // counting: a busy bar
    } else {
        m_bar->setRange(0, 100);
        m_bar->setValue(percent);
    }

    const bool showCurrent = (state == TransferState::Running || state == TransferState::Paused)
                             && !info.currentFile.isEmpty();
    m_current->setVisible(showCurrent);
    if (showCurrent) {
        const QString path = QDir::toNativeSeparators(info.currentFile);
        m_current->setText(m_current->fontMetrics().elidedText(path, Qt::ElideMiddle,
                                                               std::max(width() - 20, 100)));
        m_current->setToolTip(path);
    }

    m_up->setVisible(state == TransferState::Queued);
    m_pause->setVisible(state == TransferState::Running || state == TransferState::Paused);
    m_pause->setText(state == TransferState::Paused ? tr("Resume") : tr("Pause"));
    m_retry->setVisible(state == TransferState::Failed);
    m_show->setVisible(state == TransferState::Done || state == TransferState::Cancelled);
    m_cancel->setVisible(active || state == TransferState::Failed);

    const qsizetype failedCount = info.failures.size();
    m_failedRow->setVisible(failedCount > 0);
    if (failedCount > 0) {
        m_failed->setText(TransferTexts::failedCount(info));
        QStringList lines;
        for (const core::TransferFailure &failure : info.failures) {
            QString line = QDir::toNativeSeparators(failure.item.source) + QStringLiteral(" — ")
                           + TransferTexts::error(failure.kind);
            if (!failure.detail.isEmpty())
                line += QStringLiteral(" (") + failure.detail.trimmed() + QLatin1Char(')');
            lines << line;
        }
        const QString text = lines.join(QLatin1Char('\n'));
        if (m_reasons->toPlainText() != text) {
            m_reasons->setPlainText(text);
            // As high as the reasons, up to kReasonsLines; more scroll.
            const int shown = static_cast<int>(std::min<qsizetype>(lines.size(), kReasonsLines));
            const int margins = 2 * (m_reasons->frameWidth()
                                     + static_cast<int>(m_reasons->document()->documentMargin()));
            const int scrollBar = m_reasons->horizontalScrollBar()->sizeHint().height();
            m_reasons->setFixedHeight(shown * m_reasons->fontMetrics().lineSpacing() + margins
                                      + scrollBar);
        }
        // Whoever opens the list after a failure wants the reason: shown at once.
        if (!m_reasonsOpened) {
            m_reasonsOpened = true;
            m_reasonsButton->setChecked(true);
        }
    } else {
        m_reasonsOpened = false;
        m_reasonsButton->setChecked(false);
    }

    if (info.conflict && state == TransferState::DecisionNeeded) {
        const QString key = info.conflict->source + QLatin1Char('|') + info.conflict->targetPath;
        if (key != m_conflictKey)
            buildConflict(*info.conflict);
        m_conflictKey = key;
        m_conflictBox->show();
    } else {
        m_conflictKey.clear();
        m_conflictBox->hide();
    }
}

void TransferRow::buildConflict(const core::TransferConflict &conflict)
{
    delete m_conflictBox->layout();
    qDeleteAll(m_conflictBox->findChildren<QWidget *>(Qt::FindDirectChildrenOnly));

    auto *layout = new QVBoxLayout(m_conflictBox);
    layout->setContentsMargins(0, 4, 0, 0);
    layout->setSpacing(3);
    const QString name = QFileInfo(conflict.targetPath).fileName();
    auto *question = new QLabel(tr("“%1” is already in the target folder").arg(name), m_conflictBox);
    question->setTextFormat(Qt::PlainText);
    question->setMinimumWidth(1);
    layout->addWidget(question);

    const bool bothSized = conflict.incoming.size && conflict.existing.size;
    const bool incomingLarger = bothSized && *conflict.incoming.size > *conflict.existing.size;
    const bool existingLarger = bothSized && *conflict.existing.size > *conflict.incoming.size;
    const bool incomingNewer = conflict.incoming.modifiedUtc > conflict.existing.modifiedUtc;
    const bool existingNewer = conflict.existing.modifiedUtc > conflict.incoming.modifiedUtc;
    auto *sides = new QLabel(m_conflictBox);
    sides->setTextFormat(Qt::RichText);
    sides->setText(tr("New: %1<br>Existing: %2")
                       .arg(sideText(conflict.incoming, incomingLarger, incomingNewer),
                            sideText(conflict.existing, existingLarger, existingNewer)));
    layout->addWidget(sides);

    // "For all" comes first on the line, so it is seen before a choice is made. Unchecked:
    // nothing is answered in bulk unless the user asks.
    auto *choices = new QHBoxLayout;
    choices->setSpacing(4);
    m_forAll = new QCheckBox(tr("For all in this task"), m_conflictBox);
    choices->addWidget(m_forAll);
    choices->addSpacing(8);
    for (const core::ConflictChoice choice : core::allowedConflictChoices(conflict.kind)) {
        auto *button = new QPushButton(TransferTexts::choice(choice), m_conflictBox);
        choices->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, choice] { answer(choice); });
    }
    choices->addStretch(1);
    layout->addLayout(choices);

    m_otherNameRow = new QWidget(m_conflictBox);
    auto *other = new QHBoxLayout(m_otherNameRow);
    other->setContentsMargins(0, 0, 0, 0);
    m_otherName = new QLineEdit(m_otherNameRow);
    m_otherName->setText(name);
    other->addWidget(m_otherName, 1);
    auto *ok = new QPushButton(tr("OK"), m_otherNameRow);
    other->addWidget(ok);
    m_otherNameError = new QLabel(m_otherNameRow);
    m_otherNameError->setTextFormat(Qt::PlainText);
    other->addWidget(m_otherNameError);
    m_otherNameRow->hide();
    layout->addWidget(m_otherNameRow);

    const QString folder = QFileInfo(conflict.targetPath).absolutePath();
    connect(m_otherName, &QLineEdit::textChanged, this, [this, folder](const QString &text) {
        m_otherNameError->setText(TransferTexts::nameProblem(core::checkNewName(folder, text)));
    });
    connect(m_otherName, &QLineEdit::returnPressed, this, &TransferRow::submitOtherName);
    connect(ok, &QPushButton::clicked, this, &TransferRow::submitOtherName);
}

void TransferRow::answer(core::ConflictChoice choice)
{
    if (choice == core::ConflictChoice::OtherName) {
        m_otherNameRow->show();
        m_otherName->setFocus();
        m_otherName->selectAll();
        return;
    }
    m_queue.answer(m_id, {choice, {}, m_forAll && m_forAll->isChecked()});
}

void TransferRow::submitOtherName()
{
    if (!m_info.conflict)
        return;
    const QString text = m_otherName->text();
    const core::NameProblem problem =
        core::checkNewName(QFileInfo(m_info.conflict->targetPath).absolutePath(), text);
    m_otherNameError->setText(TransferTexts::nameProblem(problem));
    if (problem == core::NameProblem::None)
        m_queue.answer(m_id, {core::ConflictChoice::OtherName, text, false});
}

// ---------------------------------------------------------------- TransfersPanel

TransfersPanel::TransfersPanel(core::TransferQueue &queue, QWidget *parent)
    : QFrame(parent)
    , m_queue(queue)
{
    setFrameShape(QFrame::StyledPanel);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(4);

    auto *header = new QHBoxLayout;
    auto *title = new QLabel(tr("Transfers"), this);
    QFont bold = title->font();
    bold.setBold(true);
    title->setFont(bold);
    header->addWidget(title);
    header->addStretch(1);
    m_cancelAll = new QPushButton(tr("Cancel all"), this);
    m_clear = new QPushButton(tr("Clear"), this);
    m_clear->setToolTip(tr("Remove the finished transfers from the list"));
    auto *close = new QPushButton(tr("Hide"), this);
    header->addWidget(m_cancelAll);
    header->addWidget(m_clear);
    header->addWidget(close);
    layout->addLayout(header);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *content = new QWidget(m_scroll);
    m_rowsLayout = new QVBoxLayout(content);
    m_rowsLayout->setContentsMargins(0, 0, 0, 0);
    m_rowsLayout->setSpacing(4);
    m_empty = new QLabel(tr("No transfers"), content);
    m_rowsLayout->addWidget(m_empty);
    m_rowsLayout->addStretch(1);
    m_scroll->setWidget(content);
    layout->addWidget(m_scroll, 1);

    connect(m_cancelAll, &QPushButton::clicked, &m_queue, &core::TransferQueue::cancelAll);
    connect(m_clear, &QPushButton::clicked, &m_queue, &core::TransferQueue::clearFinished);
    connect(close, &QPushButton::clicked, this, &QWidget::hide);
    fitHeight();
}

void TransfersPanel::showEvent(QShowEvent *event)
{
    QFrame::showEvent(event);
    // The share of the window follows the window height.
    window()->removeEventFilter(this);
    window()->installEventFilter(this);
    fitHeight();
}

bool TransfersPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == window() && event->type() == QEvent::Resize && isVisible())
        fitHeight();
    return QFrame::eventFilter(watched, event);
}

TransferRow *TransfersPanel::firstRow(bool (TransferRow::*test)() const) const
{
    for (int i = 0; i < m_rowsLayout->count(); ++i) {
        auto *row = qobject_cast<TransferRow *>(m_rowsLayout->itemAt(i)->widget());
        if (row && (row->*test)())
            return row;
    }
    return nullptr;
}

void TransfersPanel::fitHeight()
{
    QWidget *content = m_scroll->widget();
    content->layout()->activate();
    const QMargins margins = layout()->contentsMargins();
    const int chrome = margins.top() + margins.bottom() + 2 * frameWidth()
                       + layout()->itemAt(0)->sizeHint().height() + layout()->spacing();
    const int wanted = chrome + content->sizeHint().height();
    int most = std::max(kPanelHeight, window()->height() * kWindowShare / 100);
    if (const TransferRow *decision = firstRow(&TransferRow::needsDecision))
        most = std::max(most, chrome + decision->sizeHint().height());
    const int height = std::min(wanted, most);
    if (height != this->height() || minimumHeight() != height)
        setFixedHeight(height);
}

void TransfersPanel::scrollToAttention()
{
    TransferRow *row = firstRow(&TransferRow::needsDecision);
    if (!row)
        row = firstRow(&TransferRow::hasProblem);
    if (!row)
        return;
    // After the layout has placed the rows.
    QTimer::singleShot(0, this, [this, id = row->id()] {
        if (TransferRow *target = m_rows.value(id)) {
            m_scroll->widget()->layout()->activate();
            m_scroll->ensureWidgetVisible(target, 0, 0);
        }
    });
}

void TransfersPanel::refreshFromQueue()
{
    const QList<core::TransferTaskInfo> tasks = m_queue.tasks();
    QSet<quint64> present;
    bool anyActive = false;
    bool anyFinished = false;
    int position = 1; // after m_empty
    for (const core::TransferTaskInfo &task : tasks) {
        present.insert(task.id);
        anyActive = anyActive || core::isActiveTransferState(task.state);
        anyFinished = anyFinished || core::isFinishedTransferState(task.state);
        TransferRow *row = m_rows.value(task.id);
        if (!row) {
            row = new TransferRow(m_queue, task.id, m_scroll->widget());
            connect(row, &TransferRow::showFolder, this, &TransfersPanel::showFolder);
            m_rows.insert(task.id, row);
        }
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
            it.value()->deleteLater();
            it = m_rows.erase(it);
        } else {
            ++it;
        }
    }
    m_empty->setVisible(tasks.isEmpty());
    // Unavailable actions are hidden, not greyed (SPEC).
    m_cancelAll->setVisible(anyActive);
    m_clear->setVisible(anyFinished);
    fitHeight();

    // A new decision comes into view by itself (with two or more tasks it can be lower down).
    const TransferRow *decision = firstRow(&TransferRow::needsDecision);
    const QString shown = decision ? QString::number(decision->id()) + QLatin1Char('|')
                                         + decision->info().conflict->targetPath
                                   : QString();
    if (shown != m_decisionShown) {
        m_decisionShown = shown;
        if (decision)
            scrollToAttention();
    }
}

} // namespace duo::app
