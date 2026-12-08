#pragma once

#include <QAbstractButton>
#include <QFrame>
#include <QHash>

#include "duo/core/transfers/transfer_queue.h"

class QCheckBox;
class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace duo::app {

// The one question of a task (docs/design/transfer-conflicts.md, sections 3 and 4), in one
// light frame. Many different files: "У «AZ» вже є 140 файлів з такими самими назвами, але
// іншим вмістом. Які версії залишити?" with Нові / Наявні / Новіші з двох / Обидві and
// "Вирішити для кожного…", then a grey line with what is done without asking. One file: the
// file, its two versions (size and date, the larger and the newer in bold) and Новий /
// Наявний / Обидва. "Вирішити для кожного…" turns the card into a list with one check box
// per version, nothing ticked, and "Готово" only when every row has a tick. No button is
// the default: Enter does nothing; Escape cancels the task.
class QuestionCard : public QFrame
{
    Q_OBJECT

public:
    explicit QuestionCard(QWidget *parent = nullptr);

    // `targetFolder`: the task's target, named in the question.
    void build(const core::TransferQuestion &question, const QString &targetFolder);
    void showList(); // "Вирішити для кожного…"
    bool showsList() const { return m_listShown; }
    // The list's check boxes and "Готово" (the probe ticks them).
    const QList<QCheckBox *> &incomingBoxes() const { return m_keepIncoming; }
    const QList<QCheckBox *> &existingBoxes() const { return m_keepExisting; }
    QCheckBox *allIncomingBox() const { return m_allIncoming; }
    QPushButton *doneButton() const { return m_done; }
    // The list's height for the room the panel has: `spare` pixels more (or fewer, when
    // negative) than now, at least three rows, at most all of them up to nine.
    void fitList(int spare);

signals:
    void answered(const core::ConflictAnswer &answer);
    void cancelTask();
    void heightChanged(); // built anew or turned into the list

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void keepTicksVisible();
    void clear();
    void buildMany();
    void buildOne();
    QPushButton *addOutcome(QLayout *layout, const QString &text, core::ConflictOutcome outcome);
    void updateDone();

    core::TransferQuestion m_question;
    QString m_targetFolder;
    QWidget *m_list = nullptr;
    int m_listLeast = 0;
    int m_listMost = 0;
    bool m_listShown = false;
    QList<QCheckBox *> m_keepIncoming; // the list: one per file
    QList<QCheckBox *> m_keepExisting;
    QCheckBox *m_allIncoming = nullptr;
    QCheckBox *m_allExisting = nullptr;
    QPushButton *m_done = nullptr;
};

// One task in the transfers list (020-fix-6): one line "Переміщення · 6 з 67 об'єктів ·
// Telegram Desktop → AZ" followed by the task's own buttons (Pause / Resume, Cancel, Up,
// Retry, Show); under it the thin bar with sizes, speed and time left in small grey text;
// "Failed: N objects" with "Retry failed" and the reasons, always shown (020-fix-7); a
// question as a QuestionCard. Everything stays
// within kRowWidth, so nothing is far from the rest on a wide window. When the line does not
// fit, its route is shortened in the middle; the buttons never wrap or hide. The current file
// and the full folders are the line's tooltip.
class TransferRow : public QFrame
{
    Q_OBJECT

public:
    static constexpr int kRowWidth = 720;

    TransferRow(core::TransferQueue &queue, quint64 id, QWidget *parent = nullptr);

    quint64 id() const { return m_id; }
    void setInfo(const core::TransferTaskInfo &info);
    const core::TransferTaskInfo &info() const { return m_info; }
    // A decision waits here, or the task did not start, or some of its objects failed.
    bool needsDecision() const;
    bool hasProblem() const;
    QuestionCard *card() const { return m_card; }
    QString lineText() const; // the task line as shown

signals:
    // "Show": open this folder in the active pane.
    void showFolder(const QString &folder);
    void heightChanged(); // the question card changed its height

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QPushButton *addButton(QLayout *layout, const QString &text);
    void updateLine();

    core::TransferQueue &m_queue;
    quint64 m_id;
    core::TransferTaskInfo m_info;
    QLabel *m_line = nullptr;
    QString m_headline;
    QString m_route;
    QWidget *m_barRow = nullptr;
    QProgressBar *m_bar = nullptr;
    QLabel *m_details = nullptr;
    QPushButton *m_pause = nullptr;
    QPushButton *m_cancel = nullptr;
    QPushButton *m_up = nullptr;
    QPushButton *m_retry = nullptr;
    QPushButton *m_show = nullptr;
    QWidget *m_failedRow = nullptr;
    QLabel *m_failed = nullptr;
    QPlainTextEdit *m_reasons = nullptr;
    QuestionCard *m_card = nullptr;
    QString m_questionKey; // the question shown, so a new one rebuilds the card
};

// A small painted ⌄ (no font glyph): "hide the panel". A chevron, not ×, so it is not read
// as "cancel this task".
class HideChevron : public QAbstractButton
{
    Q_OBJECT

public:
    explicit HideChevron(QWidget *parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

// The flat, non-modal list of transfers above the window status bar (task 020): one
// TransferRow per task that needs to be seen, no title line; at the right edge, on the first
// task's line, "Cancel all" (two or more active tasks) and ⌄ to hide it (020-fix-6). Escape
// with the focus in it hides it too. A task that ended well is not listed: the status bar
// block shows its result (020-fix-5). It never takes the keyboard from the panes unless clicked.
// When nothing is left to list, it hides itself (020-fix-7).
class TransfersPanel : public QFrame
{
    Q_OBJECT

public:
    explicit TransfersPanel(core::TransferQueue &queue, QWidget *parent = nullptr);

    // Reads the queue again (on its changed()).
    void refreshFromQueue();
    TransferRow *row(quint64 id) const { return m_rows.value(id); }
    bool isEmpty() const { return m_rows.isEmpty(); }
    // Scrolls to the first row that waits for a decision, else to the first with a problem.
    void scrollToAttention();

signals:
    void showFolder(const QString &folder);
    // ⌄ was clicked, or Escape pressed in the panel.
    void hiddenByUser();
    // The last row went away, so the panel hid itself.
    void hiddenAsEmpty();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    // The panel grows to show its rows, up to a share of the window, but always enough to show
    // a whole row that waits for a decision; past that, it scrolls.
    void fitHeight();
    TransferRow *firstRow(bool (TransferRow::*test)() const) const;

    core::TransferQueue &m_queue;
    QString m_decisionShown; // the decision last scrolled to, so the user can scroll away
    QPushButton *m_cancelAll = nullptr;
    QWidget *m_corner = nullptr; // "Cancel all" and ⌄
    QScrollArea *m_scroll = nullptr;
    QVBoxLayout *m_rowsLayout = nullptr;
    QHash<quint64, TransferRow *> m_rows;
};

} // namespace duo::app
