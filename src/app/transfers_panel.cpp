#include "transfers_panel.h"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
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

// ---------------------------------------------------------------- QuestionCard

namespace {

QString dateText(const QDateTime &utc)
{
    return utc.isValid() ? QLocale::system().toString(utc.toLocalTime(), QLocale::ShortFormat)
                         : QString();
}

// A cell of the facts: equal-width digits where the font has them, bold when it wins.
QLabel *factLabel(QWidget *parent, const QString &text, bool strong, Qt::Alignment align)
{
    auto *label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    QFont font = label->font();
    font.setFeature(QFont::Tag("tnum"), 1);
    font.setBold(strong);
    label->setFont(font);
    label->setAlignment(align | Qt::AlignVCenter);
    return label;
}

// The folder's own name; a drive or the root as it is written.
QString folderName(const QString &path)
{
    const QString name = QFileInfo(QDir::cleanPath(path)).fileName();
    return name.isEmpty() ? QDir::toNativeSeparators(path) : name;
}

} // namespace

QuestionCard::QuestionCard(QWidget *parent)
    : QFrame(parent)
{
    // A click on the card gives it the keyboard (Escape); it never takes it by itself.
    setFocusPolicy(Qt::ClickFocus);
    connect(qApp, &QApplication::focusChanged, this, [this] { update(); });
    keepTicksVisible();
}

// Qt's dark Windows 11 palette gives an inactive window the window colour as its accent, so a
// ticked check box vanished while another program was in front. The card keeps the active
// accent, as the popups keep their selection colour.
void QuestionCard::keepTicksVisible()
{
    QPalette colors = palette();
    const QColor accent = colors.color(QPalette::Active, QPalette::Accent);
    if (colors.color(QPalette::Inactive, QPalette::Accent) == accent)
        return;
    colors.setColor(QPalette::Inactive, QPalette::Accent, accent);
    setPalette(colors);
}

void QuestionCard::changeEvent(QEvent *event)
{
    QFrame::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange)
        keepTicksVisible(); // the theme changed: the new active accent
}

void QuestionCard::clear()
{
    delete layout();
    qDeleteAll(findChildren<QWidget *>(Qt::FindDirectChildrenOnly));
    m_keepIncoming.clear();
    m_keepExisting.clear();
    m_allIncoming = m_allExisting = nullptr;
    m_done = nullptr;
    m_list = nullptr;
}

void QuestionCard::build(const core::TransferQuestion &question, const QString &targetFolder)
{
    m_question = question;
    m_targetFolder = targetFolder;
    m_listShown = false;
    clear();
    if (question.files.size() == 1)
        buildOne();
    else
        buildMany();
    emit heightChanged();
}

void QuestionCard::fitList(int spare)
{
    if (!m_list)
        return;
    const int height = std::clamp(m_list->maximumHeight() + spare, m_listLeast, m_listMost);
    if (height != m_list->maximumHeight())
        m_list->setFixedHeight(height);
}

QPushButton *QuestionCard::addOutcome(QLayout *layout, const QString &text,
                                      core::ConflictOutcome outcome)
{
    auto *button = new QPushButton(text, this);
    // No default: a conflict has no safe answer (design, principle 3).
    button->setAutoDefault(false);
    button->setDefault(false);
    layout->addWidget(button);
    connect(button, &QPushButton::clicked, this,
            [this, outcome] { emit answered(core::ConflictAnswer::all(outcome)); });
    return button;
}

void QuestionCard::buildMany()
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(4);
    const int count = static_cast<int>(m_question.files.size());
    auto *question = new QLabel(
        tr("“%1” already has %n file(s) with the same names but other content.", nullptr, count)
                .arg(folderName(m_targetFolder))
            + QLatin1Char(' ') + tr("Which versions to keep?"),
        this);
    question->setTextFormat(Qt::PlainText);
    question->setWordWrap(true);
    QFont bold = question->font();
    bold.setBold(true);
    question->setFont(bold);
    layout->addWidget(question);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(4);
    addOutcome(buttons, tr("New ones"), core::ConflictOutcome::Incoming);
    addOutcome(buttons, tr("Existing ones"), core::ConflictOutcome::Existing);
    addOutcome(buttons, tr("The newer of the two"), core::ConflictOutcome::Newer);
    addOutcome(buttons, tr("Both", "versions of many files"), core::ConflictOutcome::Both);
    buttons->addSpacing(16);
    auto *each = new QPushButton(tr("Decide for each…"), this);
    each->setFlat(true);
    each->setAutoDefault(false);
    each->setCursor(Qt::PointingHandCursor);
    buttons->addWidget(each);
    buttons->addStretch(1);
    layout->addLayout(buttons);
    connect(each, &QPushButton::clicked, this, &QuestionCard::showList);

    // What is done without asking: only the parts that apply.
    QStringList info;
    if (m_question.sameFiles > 0)
        info << tr("%n more file(s) are the same: left alone.", nullptr,
                   static_cast<int>(m_question.sameFiles));
    if (m_question.mergedFolders > 0)
        info << tr("Folders with the same names are merged (%1).").arg(m_question.mergedFolders);
    if (!info.isEmpty()) {
        QLabel *grey = smallLabel(this);
        grey->setText(info.join(QLatin1Char(' ')));
        grey->setWordWrap(true);
        layout->addWidget(grey);
    }
}

void QuestionCard::buildOne()
{
    const core::TransferConflict &file = m_question.files.first();
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(4);
    auto *question = new QLabel(tr("“%1” is already in “%2”")
                                    .arg(QFileInfo(file.targetPath).fileName(),
                                         folderName(QFileInfo(file.targetPath).absolutePath())),
                                this);
    question->setTextFormat(Qt::PlainText);
    question->setMinimumWidth(1);
    question->setToolTip(QDir::toNativeSeparators(file.targetPath));
    QFont bold = question->font();
    bold.setBold(true);
    question->setFont(bold);
    layout->addWidget(question);

    // Facts, not adjectives: the larger and the newer value in bold.
    auto *grid = new QGridLayout;
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(16);
    grid->setVerticalSpacing(1);
    grid->addWidget(smallLabel(this), 0, 0);
    QLabel *sizeHead = smallLabel(this);
    sizeHead->setText(tr("Size"));
    sizeHead->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    grid->addWidget(sizeHead, 0, 1);
    QLabel *dateHead = smallLabel(this);
    dateHead->setText(tr("Modified"));
    grid->addWidget(dateHead, 0, 2);
    const core::ConflictSide &in = file.incoming;
    const core::ConflictSide &ex = file.existing;
    const struct
    {
        QString label;
        const core::ConflictSide &side;
        bool larger;
        bool newer;
    } rows[] = {{tr("New", "one version"), in, in.size > ex.size, in.modifiedUtc > ex.modifiedUtc},
                {tr("Existing", "one version"), ex, ex.size > in.size, ex.modifiedUtc > in.modifiedUtc}};
    for (int r = 0; r < 2; ++r) {
        grid->addWidget(factLabel(this, rows[r].label, false, Qt::AlignLeft), r + 1, 0);
        grid->addWidget(factLabel(this, TransferTexts::size(rows[r].side.size), rows[r].larger,
                                  Qt::AlignRight),
                        r + 1, 1);
        grid->addWidget(factLabel(this, dateText(rows[r].side.modifiedUtc), rows[r].newer,
                                  Qt::AlignLeft),
                        r + 1, 2);
    }
    grid->setColumnStretch(3, 1);
    layout->addLayout(grid);

    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(4);
    auto *which = new QLabel(tr("Which one to keep?"), this);
    buttons->addWidget(which);
    buttons->addSpacing(8);
    addOutcome(buttons, tr("New", "keep one version"), core::ConflictOutcome::Incoming);
    addOutcome(buttons, tr("Existing", "keep one version"), core::ConflictOutcome::Existing);
    addOutcome(buttons, tr("Both", "versions of one file"), core::ConflictOutcome::Both);
    buttons->addStretch(1);
    layout->addLayout(buttons);
}

void QuestionCard::showList()
{
    clear();
    m_listShown = true;
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(4);
    QString from;
    if (!m_question.files.isEmpty())
        from = folderName(QFileInfo(m_question.files.first().source).absolutePath());

    // One row per file: its name, then each version with its own check box.
    auto *rows = new QWidget(this);
    auto *grid = new QGridLayout(rows);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(2);
    QLabel *newHead = smallLabel(rows);
    newHead->setText(tr("New ones (from “%1”)").arg(from));
    grid->addWidget(newHead, 0, 1, 1, 3);
    QLabel *oldHead = smallLabel(rows);
    oldHead->setText(tr("Existing ones (in “%1”)").arg(folderName(m_targetFolder)));
    grid->addWidget(oldHead, 0, 4, 1, 3);
    int r = 1;
    for (const core::TransferConflict &file : std::as_const(m_question.files)) {
        const core::ConflictSide &in = file.incoming;
        const core::ConflictSide &ex = file.existing;
        auto *name = new QLabel(QFileInfo(file.targetPath).fileName(), rows);
        name->setTextFormat(Qt::PlainText);
        name->setToolTip(QDir::toNativeSeparators(file.source) + QLatin1Char('\n')
                         + QDir::toNativeSeparators(file.targetPath));
        grid->addWidget(name, r, 0);
        auto *keepIn = new QCheckBox(rows);
        keepIn->setAccessibleName(tr("Keep the new version of %1").arg(name->text()));
        grid->addWidget(keepIn, r, 1);
        grid->addWidget(factLabel(rows, TransferTexts::size(in.size), in.size > ex.size, Qt::AlignRight), r, 2);
        grid->addWidget(factLabel(rows, dateText(in.modifiedUtc), in.modifiedUtc > ex.modifiedUtc, Qt::AlignLeft), r, 3);
        auto *keepEx = new QCheckBox(rows);
        keepEx->setAccessibleName(tr("Keep the existing version of %1").arg(name->text()));
        grid->addWidget(keepEx, r, 4);
        grid->addWidget(factLabel(rows, TransferTexts::size(ex.size), ex.size > in.size, Qt::AlignRight), r, 5);
        grid->addWidget(factLabel(rows, dateText(ex.modifiedUtc), ex.modifiedUtc > in.modifiedUtc, Qt::AlignLeft), r, 6);
        m_keepIncoming << keepIn;
        m_keepExisting << keepEx;
        connect(keepIn, &QCheckBox::toggled, this, &QuestionCard::updateDone);
        connect(keepEx, &QCheckBox::toggled, this, &QuestionCard::updateDone);
        ++r;
    }
    grid->setColumnStretch(7, 1);
    // A scrolling list, not a dialog: up to nine rows, then it scrolls; fewer when the panel
    // has less room (fitList), but always three.
    auto *scroll = new QScrollArea(this);
    scroll->setWidget(rows);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    rows->adjustSize();
    const int rowHeight = rows->sizeHint().height() / std::max(1, r);
    m_listMost = std::min(rows->sizeHint().height(), rowHeight * 9) + 2;
    m_listLeast = std::min(m_listMost, rowHeight * 3 + 2);
    scroll->setFixedHeight(m_listMost);
    m_list = scroll;
    layout->addWidget(scroll);

    auto *bottom = new QHBoxLayout;
    bottom->setSpacing(12);
    m_allIncoming = new QCheckBox(tr("all new"), this);
    m_allExisting = new QCheckBox(tr("all existing"), this);
    bottom->addWidget(m_allIncoming);
    bottom->addWidget(m_allExisting);
    bottom->addStretch(1);
    m_done = new QPushButton(tr("Done", "the list of files"), this);
    m_done->setAutoDefault(false);
    m_done->setDefault(false);
    bottom->addWidget(m_done);
    layout->addLayout(bottom);
    // A click sets the whole column; the box then follows the rows.
    connect(m_allIncoming, &QCheckBox::clicked, this, [this](bool on) {
        for (QCheckBox *box : std::as_const(m_keepIncoming))
            box->setChecked(on);
    });
    connect(m_allExisting, &QCheckBox::clicked, this, [this](bool on) {
        for (QCheckBox *box : std::as_const(m_keepExisting))
            box->setChecked(on);
    });
    connect(m_done, &QPushButton::clicked, this, [this] {
        QList<core::KeepVersions> keep;
        for (qsizetype i = 0; i < m_keepIncoming.size(); ++i) {
            core::KeepVersions row;
            row.incoming = m_keepIncoming[i]->isChecked();
            row.existing = m_keepExisting[i]->isChecked();
            keep << row;
        }
        emit answered(core::ConflictAnswer::each(keep));
    });
    updateDone();
    emit heightChanged();
}

void QuestionCard::updateDone()
{
    if (!m_done)
        return;
    bool everyRow = true;
    bool allIn = !m_keepIncoming.isEmpty();
    bool allEx = !m_keepExisting.isEmpty();
    for (qsizetype i = 0; i < m_keepIncoming.size(); ++i) {
        const bool in = m_keepIncoming[i]->isChecked();
        const bool ex = m_keepExisting[i]->isChecked();
        everyRow = everyRow && (in || ex);
        allIn = allIn && in;
        allEx = allEx && ex;
    }
    // No hidden default: "Готово" waits until every row says which version stays.
    m_done->setEnabled(everyRow);
    m_allIncoming->setChecked(allIn);
    m_allExisting->setChecked(allEx);
}

void QuestionCard::keyPressEvent(QKeyEvent *event)
{
    if (event->modifiers() == Qt::NoModifier) {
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

void QuestionCard::paintEvent(QPaintEvent *event)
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

    m_card = new QuestionCard(content);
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
    connect(m_card, &QuestionCard::answered, this,
            [this](const core::ConflictAnswer &answer) { m_queue.answer(m_id, answer); });
    connect(m_card, &QuestionCard::cancelTask, this, [this] { m_queue.cancel(m_id); });
    connect(m_card, &QuestionCard::heightChanged, this, &TransferRow::heightChanged);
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
        // A new question rebuilds the card; the same one keeps what was ticked.
        const QString key = QString::number(info.question->files.size()) + QLatin1Char('|')
                            + info.question->files.first().source;
        if (key != m_questionKey)
            m_card->build(*info.question, info.targetFolder);
        m_questionKey = key;
        m_card->show();
    } else {
        m_questionKey.clear();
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
    int most = std::max(kPanelHeight, window()->height() * kWindowShare / 100);
    if (TransferRow *decision = firstRow(&TransferRow::needsDecision)) {
        // The list of files takes the room there is, so the whole card stays in view.
        decision->card()->fitList(most - chrome - decision->sizeHint().height());
        content->layout()->activate();
        most = std::max(most, chrome + decision->sizeHint().height());
    }
    const int wanted = chrome + std::max(content->sizeHint().height(), m_corner->sizeHint().height());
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
            // After the card's layout has settled.
            connect(row, &TransferRow::heightChanged, this, [this] {
                QTimer::singleShot(0, this, [this] {
                    fitHeight();
                    scrollToAttention();
                });
            }, Qt::QueuedConnection);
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
                                         + decision->info().question->files.first().targetPath
                                   : QString();
    if (shown != m_decisionShown) {
        m_decisionShown = shown;
        if (decision)
            scrollToAttention();
    }
}

} // namespace duo::app
