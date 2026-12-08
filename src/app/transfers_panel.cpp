#include "transfers_panel.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QFileInfo>
#include <QGridLayout>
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

#include "transfer_attention.h"
#include "transfer_texts.h"

namespace duo::app {

namespace {

constexpr int kPanelHeight = 260;      // the usual most: room for about two rows
constexpr int kWindowShare = 45;       // percent of the window height the panel may take
constexpr int kReasonsLines = 5;       // more reasons scroll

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

// ---------------------------------------------------------------- DecisionCard

DecisionCard::DecisionCard(QWidget *parent)
    : QFrame(parent)
{
    // A click on the card (not only on its buttons) gives it the keyboard: Enter and Escape.
    setFocusPolicy(Qt::ClickFocus);
    // The frame shows whether the keys go to the card.
    connect(qApp, &QApplication::focusChanged, this, [this] { update(); });
}

core::ConflictChoice DecisionCard::mainChoice(core::ConflictKind kind)
{
    switch (kind) {
    case core::ConflictKind::FolderOnFolder:
        return core::ConflictChoice::Merge;
    case core::ConflictKind::FileOnFile:
        return core::ConflictChoice::Replace;
    case core::ConflictKind::FileAndFolder:
        return core::ConflictChoice::KeepBoth;
    }
    return core::ConflictChoice::Skip;
}

bool DecisionCard::forAll() const
{
    return m_forAll && m_forAll->isChecked();
}

std::optional<core::ConflictChoice> DecisionCard::sameFilesRule() const
{
    if (!m_sameFiles || !m_sameFilesRow || m_sameFilesRow->isHidden())
        return core::ConflictChoice::ReplaceIfNewer; // nothing to decide; never asks
    const int value = m_sameFiles->currentData().toInt();
    if (value < 0)
        return std::nullopt;
    return static_cast<core::ConflictChoice>(value);
}

void DecisionCard::setSameNameFiles(std::optional<qint64> count)
{
    if (!m_conflict || m_conflict->kind != core::ConflictKind::FolderOnFolder || !m_question)
        return;
    m_conflict->sameNameFiles = count;
    const QString name = QFileInfo(m_conflict->targetPath).fileName();
    const QString head = tr("Folder “%1” is already in the target folder").arg(name);
    m_question->setText(count ? head + QStringLiteral(" · ")
                                    + tr("same-name files inside: %1").arg(*count)
                              : head + QStringLiteral(" · ") + tr("counting…"));
    // Nothing to decide about when no file inside meets another.
    m_sameFilesRow->setVisible(!count || *count > 0);
}

void DecisionCard::build(const core::TransferConflict &conflict)
{
    m_conflict = conflict;
    delete layout();
    qDeleteAll(findChildren<QWidget *>(Qt::FindDirectChildrenOnly));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(4);
    const QString name = QFileInfo(conflict.targetPath).fileName();
    const bool folders = conflict.kind == core::ConflictKind::FolderOnFolder;
    m_question = new QLabel(tr("“%1” is already in the target folder").arg(name), this);
    m_question->setTextFormat(Qt::PlainText);
    m_question->setMinimumWidth(1);
    QFont bold = m_question->font();
    bold.setBold(true);
    m_question->setFont(bold);
    layout->addWidget(m_question);

    // "New" and "Existing" in a small grid: label, size (right-aligned), date and time, with
    // equal-width digits where the font has them, so equal parts sit under each other. The
    // larger and the newer are bold; a folder says so in the size column.
    const bool bothSized = conflict.incoming.size && conflict.existing.size;
    const bool incomingLarger = bothSized && *conflict.incoming.size > *conflict.existing.size;
    const bool existingLarger = bothSized && *conflict.existing.size > *conflict.incoming.size;
    const bool incomingNewer = conflict.incoming.modifiedUtc > conflict.existing.modifiedUtc;
    const bool existingNewer = conflict.existing.modifiedUtc > conflict.incoming.modifiedUtc;
    QFont digits = font();
    digits.setFeature(QFont::Tag("tnum"), 1);
    auto cell = [this, &digits](const QString &text, bool strong, Qt::Alignment align) {
        auto *label = new QLabel(text, this);
        label->setTextFormat(Qt::PlainText);
        QFont f = digits;
        f.setBold(strong);
        label->setFont(f);
        label->setAlignment(align | Qt::AlignVCenter);
        return label;
    };
    auto *grid = new QGridLayout;
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(1);
    const struct
    {
        QString label;
        const core::ConflictSide &side;
        bool larger;
        bool newer;
    } rows[] = {{folders ? tr("New:", "a folder") : tr("New:"), conflict.incoming, incomingLarger,
                 incomingNewer},
                {folders ? tr("Existing:", "a folder") : tr("Existing:"), conflict.existing,
                 existingLarger, existingNewer}};
    for (int r = 0; r < 2; ++r) {
        const core::ConflictSide &side = rows[r].side;
        grid->addWidget(cell(rows[r].label, false, Qt::AlignLeft), r, 0);
        const QString size = side.isFolder ? TransferTexts::tr("folder")
                             : side.size  ? TransferTexts::size(*side.size)
                                          : QString();
        grid->addWidget(cell(size, rows[r].larger, Qt::AlignRight), r, 1);
        const QString date =
            side.modifiedUtc.isValid()
                ? QLocale::system().toString(side.modifiedUtc.toLocalTime(), QLocale::ShortFormat)
                : QString();
        grid->addWidget(cell(date, rows[r].newer, Qt::AlignLeft), r, 2);
    }
    grid->setColumnStretch(3, 1);
    layout->addLayout(grid);

    // A folder: what Merge does with the files inside whose name is taken (020-fix-7).
    m_sameFilesRow = nullptr;
    m_sameFiles = nullptr;
    if (folders) {
        m_sameFilesRow = new QWidget(this);
        auto *rule = new QHBoxLayout(m_sameFilesRow);
        rule->setContentsMargins(0, 2, 0, 2);
        rule->setSpacing(8);
        rule->addWidget(new QLabel(tr("Same-name files:"), m_sameFilesRow));
        m_sameFiles = new QComboBox(m_sameFilesRow);
        m_sameFiles->setFocusPolicy(Qt::StrongFocus);
        const std::optional<core::ConflictChoice> rules[] = {
            core::ConflictChoice::ReplaceIfNewer, core::ConflictChoice::Replace,
            core::ConflictChoice::Skip, core::ConflictChoice::KeepBoth, std::nullopt};
        for (const std::optional<core::ConflictChoice> &r : rules)
            m_sameFiles->addItem(TransferTexts::sameFilesRule(r), r ? static_cast<int>(*r) : -1);
        rule->addWidget(m_sameFiles);
        rule->addStretch(1);
        layout->addWidget(m_sameFilesRow);
        setSameNameFiles(conflict.sameNameFiles);
    }

    // "For all" first, so it is seen before a choice; unchecked, so nothing is answered in
    // bulk unless asked. Then the main choice (the default button), the others, Skip last.
    auto *choices = new QHBoxLayout;
    choices->setSpacing(4);
    m_forAll = new QCheckBox(tr("For all in this task"), this);
    choices->addWidget(m_forAll);
    choices->addSpacing(8);
    const core::ConflictChoice main = mainChoice(conflict.kind);
    QList<core::ConflictChoice> order{main};
    for (const core::ConflictChoice choice : core::allowedConflictChoices(conflict.kind)) {
        if (choice != main && choice != core::ConflictChoice::Skip)
            order << choice;
    }
    order << core::ConflictChoice::Skip;
    for (const core::ConflictChoice choice : std::as_const(order)) {
        auto *button = new QPushButton(TransferTexts::choice(choice, folders), this);
        button->setToolTip(TransferTexts::choiceToolTip(choice));
        button->setAutoDefault(false);
        button->setDefault(choice == main);
        choices->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, choice] {
            if (choice == core::ConflictChoice::OtherName)
                showOtherName();
            else
                emit chosen(choice);
        });
    }
    choices->addStretch(1);
    layout->addLayout(choices);

    m_otherNameRow = new QWidget(this);
    auto *other = new QHBoxLayout(m_otherNameRow);
    other->setContentsMargins(0, 0, 0, 0);
    m_otherName = new QLineEdit(m_otherNameRow);
    m_otherName->setText(name);
    other->addWidget(m_otherName, 1);
    auto *ok = new QPushButton(tr("OK"), m_otherNameRow);
    ok->setAutoDefault(false);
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
    connect(m_otherName, &QLineEdit::returnPressed, this, &DecisionCard::submitOtherName);
    connect(ok, &QPushButton::clicked, this, &DecisionCard::submitOtherName);
}

void DecisionCard::showOtherName()
{
    m_otherNameRow->show();
    m_otherName->setFocus();
    m_otherName->selectAll();
}

void DecisionCard::submitOtherName()
{
    if (!m_conflict)
        return;
    const QString text = m_otherName->text();
    const core::NameProblem problem =
        core::checkNewName(QFileInfo(m_conflict->targetPath).absolutePath(), text);
    m_otherNameError->setText(TransferTexts::nameProblem(problem));
    if (problem == core::NameProblem::None)
        emit otherNameChosen(text);
}

void DecisionCard::keyPressEvent(QKeyEvent *event)
{
    // Typing the other name: Enter is that name (the line edit), Escape closes the field.
    const QWidget *focus = focusWidget();
    const bool inOtherName = focus && m_otherNameRow && m_otherNameRow->isAncestorOf(focus);
    if (m_conflict && !inOtherName && event->modifiers() == Qt::NoModifier) {
        switch (event->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
            emit chosen(mainChoice(m_conflict->kind));
            return;
        case Qt::Key_Escape:
            emit chosen(core::ConflictChoice::Skip);
            return;
        default:
            break;
        }
    }
    if (inOtherName && event->key() == Qt::Key_Escape) {
        m_otherNameRow->hide();
        setFocus();
        return;
    }
    QFrame::keyPressEvent(event);
}

void DecisionCard::paintEvent(QPaintEvent *event)
{
    QFrame::paintEvent(event);
    // A light frame: the mid tone of the palette, round corners.
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QColor line = palette().color(QPalette::Mid);
    if (hasFocus() || isAncestorOf(QApplication::focusWidget()))
        line = palette().color(QPalette::Highlight);
    painter.setPen(QPen(line, 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
}

// ---------------------------------------------------------------- TransferRow

TransferRow::TransferRow(core::TransferQueue &queue, quint64 id, QWidget *parent)
    : QFrame(parent)
    , m_queue(queue)
    , m_id(id)
{
    setFrameShape(QFrame::StyledPanel);
    auto *outer = new QHBoxLayout(this);
    outer->setContentsMargins(8, 6, 8, 6);
    auto *content = new QWidget(this);
    content->setMaximumWidth(kRowWidth);
    outer->addWidget(content, 1);
    outer->addStretch(0);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(3);

    // One line: what, how far, from where to where; then the task's own buttons.
    auto *line = new QHBoxLayout;
    line->setSpacing(4);
    m_line = new QLabel(content);
    m_line->setTextFormat(Qt::PlainText);
    m_line->setMinimumWidth(1);
    m_line->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    QFont bold = m_line->font();
    bold.setBold(true);
    m_line->setFont(bold);
    m_line->installEventFilter(this); // shortened again when its width changes
    line->addWidget(m_line, 1);
    line->addSpacing(6);
    m_pause = addButton(line, tr("Pause"));
    m_cancel = addButton(line, tr("Cancel"));
    m_up = addButton(line, tr("Up"));
    m_retry = addButton(line, tr("Retry"));
    m_show = addButton(line, tr("Show"));
    layout->addLayout(line);

    // The thin bar, and right of it what only a long copy needs.
    m_barRow = new QWidget(content);
    auto *barRow = new QHBoxLayout(m_barRow);
    barRow->setContentsMargins(0, 0, 0, 0);
    barRow->setSpacing(8);
    m_bar = new QProgressBar(m_barRow);
    m_bar->setTextVisible(false);
    m_bar->setFixedHeight(6);
    m_bar->setRange(0, 100);
    barRow->addWidget(m_bar, 1);
    m_details = smallLabel(m_barRow);
    barRow->addWidget(m_details);
    layout->addWidget(m_barRow);

    m_failedRow = new QWidget(content);
    auto *failed = new QHBoxLayout(m_failedRow);
    failed->setContentsMargins(0, 0, 0, 0);
    m_failed = new QLabel(m_failedRow);
    m_failed->setTextFormat(Qt::PlainText);
    failed->addWidget(m_failed);
    QPushButton *retryFailed = addButton(failed, tr("Retry failed"));
    failed->addStretch(1);
    layout->addWidget(m_failedRow);
    m_reasons = new QPlainTextEdit(content);
    m_reasons->setReadOnly(true);
    m_reasons->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_reasons->hide(); // shown with the failures, always open (020-fix-7)
    layout->addWidget(m_reasons);

    m_card = new DecisionCard(content);
    m_card->hide();
    layout->addWidget(m_card);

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
    connect(m_card, &DecisionCard::chosen, this, [this](core::ConflictChoice choice) {
        const std::optional<core::ConflictChoice> sameFiles =
            choice == core::ConflictChoice::Merge ? m_card->sameFilesRule() : std::nullopt;
        m_queue.answer(m_id, {choice, {}, m_card->forAll(), sameFiles});
    });
    connect(m_card, &DecisionCard::otherNameChosen, this, [this](const QString &name) {
        m_queue.answer(m_id, {core::ConflictChoice::OtherName, name, false});
    });
}

bool TransferRow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_line && event->type() == QEvent::Resize)
        updateLine();
    return QFrame::eventFilter(watched, event);
}

void TransferRow::updateLine()
{
    // The route is shortened in the middle when the line does not fit (as in the address bar).
    const QString separator = QStringLiteral(" · ");
    const QString full = m_route.isEmpty() ? m_headline : m_headline + separator + m_route;
    const QFontMetrics metrics = m_line->fontMetrics();
    const int width = m_line->width();
    QString text = full;
    if (metrics.horizontalAdvance(full) > width && !m_route.isEmpty()) {
        const int room = width - metrics.horizontalAdvance(m_headline + separator);
        text = m_headline + separator + metrics.elidedText(m_route, Qt::ElideMiddle, std::max(room, 0));
    }
    if (m_line->text() != text)
        m_line->setText(text);
}

QString TransferRow::lineText() const
{
    return m_line->text();
}

bool TransferRow::needsDecision() const
{
    return transferNeedsDecision(m_info);
}

bool TransferRow::hasProblem() const
{
    return transferHasProblem(m_info);
}

QPushButton *TransferRow::addButton(QLayout *layout, const QString &text)
{
    auto *button = new QPushButton(text, layout->parentWidget());
    button->setFocusPolicy(Qt::TabFocus);
    button->setAutoDefault(false);
    layout->addWidget(button);
    return button;
}

void TransferRow::setInfo(const core::TransferTaskInfo &info)
{
    using core::TransferState;
    m_info = info;
    const TransferState state = info.state;
    const bool active = core::isActiveTransferState(state);

    m_headline = TransferTexts::headline(info);
    m_route = TransferTexts::route(info);
    m_line->setToolTip(TransferTexts::routeToolTip(info));
    updateLine();

    const int percent = TransferTexts::percent(info);
    m_bar->setVisible(active);
    if (percent < 0) {
        m_bar->setRange(0, 0); // counting: a busy bar
    } else {
        m_bar->setRange(0, 100);
        m_bar->setValue(percent);
    }
    const QString details = TransferTexts::details(info);
    m_details->setText(details);
    m_details->setVisible(!details.isEmpty());
    m_barRow->setVisible(active);

    // Unavailable actions are hidden, not greyed (SPEC).
    m_pause->setVisible(state == TransferState::Running || state == TransferState::Paused);
    m_pause->setText(state == TransferState::Paused ? tr("Resume") : tr("Pause"));
    m_cancel->setVisible(active);
    m_up->setVisible(state == TransferState::Queued);
    m_retry->setVisible(state == TransferState::Failed);
    m_show->setVisible(state == TransferState::Done || state == TransferState::Cancelled);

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
    }
    m_reasons->setVisible(failedCount > 0);

    if (transferNeedsDecision(info)) {
        const QString key = info.conflict->source + QLatin1Char('|') + info.conflict->targetPath;
        if (key != m_conflictKey)
            m_card->build(*info.conflict);
        else
            m_card->setSameNameFiles(info.conflict->sameNameFiles); // counted meanwhile
        m_conflictKey = key;
        m_card->show();
    } else {
        m_conflictKey.clear();
        m_card->hide();
    }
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
    const int side = fontMetrics().height() + 8;
    return {side, side};
}

void HideChevron::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QPalette &pal = palette();
    if (underMouse() || isDown() || hasFocus())
        painter.fillRect(rect(), pal.color(QPalette::Midlight));
    const qreal arm = std::min(width(), height()) * 0.24;
    const QPointF centre = QRectF(rect()).center() + QPointF(0, arm * 0.35);
    painter.setPen(QPen(pal.color(QPalette::WindowText), 1.5, Qt::SolidLine, Qt::RoundCap,
                        Qt::RoundJoin));
    const QPointF points[] = {centre + QPointF(-arm, -arm * 0.7), centre + QPointF(0, arm * 0.3),
                              centre + QPointF(arm, -arm * 0.7)};
    painter.drawPolyline(points, 3);
}

// ---------------------------------------------------------------- TransfersPanel

TransfersPanel::TransfersPanel(core::TransferQueue &queue, QWidget *parent)
    : QFrame(parent)
    , m_queue(queue)
{
    setFrameShape(QFrame::StyledPanel);
    // No title line: the rows start at the top; "Cancel all" and ⌄ sit at the right edge,
    // level with the first task's line.
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(6, 4, 6, 4);
    layout->setSpacing(4);
    setFocusPolicy(Qt::ClickFocus); // Escape works after a click on the panel

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *content = new QWidget(m_scroll);
    m_rowsLayout = new QVBoxLayout(content);
    m_rowsLayout->setContentsMargins(0, 0, 0, 0);
    m_rowsLayout->setSpacing(4);
    m_rowsLayout->addStretch(1);
    m_scroll->setWidget(content);
    layout->addWidget(m_scroll, 1);

    m_corner = new QWidget(this);
    auto *corner = new QHBoxLayout(m_corner);
    corner->setContentsMargins(0, 4, 0, 0);
    corner->setSpacing(4);
    m_cancelAll = new QPushButton(tr("Cancel all"), m_corner);
    m_cancelAll->setFocusPolicy(Qt::TabFocus);
    m_cancelAll->setAutoDefault(false);
    corner->addWidget(m_cancelAll);
    auto *hide = new HideChevron(m_corner);
    hide->setToolTip(tr("Hide the panel"));
    hide->setAccessibleName(tr("Hide the panel"));
    corner->addWidget(hide);
    layout->addWidget(m_corner, 0, Qt::AlignTop);

    connect(m_cancelAll, &QPushButton::clicked, &m_queue, &core::TransferQueue::cancelAll);
    connect(hide, &QAbstractButton::clicked, this, [this] {
        this->hide();
        emit hiddenByUser();
    });
    fitHeight();
}

void TransfersPanel::keyPressEvent(QKeyEvent *event)
{
    // Escape that nothing inside took (the decision card takes it as Skip).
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
    const int chrome = margins.top() + margins.bottom() + 2 * frameWidth();
    const int wanted = chrome + std::max(content->sizeHint().height(), m_corner->sizeHint().height());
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
    int position = 0;
    int activeCount = 0;
    for (const core::TransferTaskInfo &task : tasks) {
        activeCount += core::isActiveTransferState(task.state) ? 1 : 0;
        // A task that ended well is not listed; the block shows its result (020-fix-5).
        if (transferLeavesList(task))
            continue;
        present.insert(task.id);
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
    // Nothing left to show (the last row removed or ended well): no empty panel (020-fix-7).
    if (present.isEmpty() && isVisible()) {
        hide();
        emit hiddenAsEmpty();
    }
    // Unavailable actions are hidden, not greyed (SPEC); one active task has its own Cancel.
    m_cancelAll->setVisible(activeCount >= 2);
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
