#pragma once

#include <QAbstractButton>
#include <QFrame>
#include <QHash>

#include "duo/core/transfers/transfer_queue.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace duo::app {

// The question of a conflict, in one light frame (020-fix-5): what is already there, the
// two objects, then "For all in this task" and the choices on one line, the main choice
// first and drawn as the default button, Skip last. With the keyboard focus in the card
// (a click or Tab, never given by itself), Enter means the main choice and Escape Skip.
// A folder (020-fix-7) also says how many files inside have a name that is taken, and
// "Same-name files: [Keep the newer ones]" sets what Merge does with them, so one answer
// covers the whole folder.
class DecisionCard : public QFrame
{
    Q_OBJECT

public:
    explicit DecisionCard(QWidget *parent = nullptr);

    void build(const core::TransferConflict &conflict);
    // The same conflict with its count of same-name files known (or still counted).
    void setSameNameFiles(std::optional<qint64> count);
    bool forAll() const;
    // Merge: the rule for the same-name files inside; empty: ask about each.
    std::optional<core::ConflictChoice> sameFilesRule() const;
    // The choice that Enter means: Merge, Replace or Keep both by the kind of conflict.
    static core::ConflictChoice mainChoice(core::ConflictKind kind);

signals:
    void chosen(core::ConflictChoice choice);
    void otherNameChosen(const QString &name);

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void showOtherName();
    void submitOtherName();

    std::optional<core::TransferConflict> m_conflict;
    QLabel *m_question = nullptr;
    QWidget *m_sameFilesRow = nullptr;
    QComboBox *m_sameFiles = nullptr;
    QCheckBox *m_forAll = nullptr;
    QWidget *m_otherNameRow = nullptr;
    QLineEdit *m_otherName = nullptr;
    QLabel *m_otherNameError = nullptr;
};

// One task in the transfers list (020-fix-6): one line "Переміщення · 6 з 67 об'єктів ·
// Telegram Desktop → AZ" followed by the task's own buttons (Pause / Resume, Cancel, Up,
// Retry, Show); under it the thin bar with sizes, speed and time left in small grey text;
// "Failed: N objects" with "Retry failed" and the reasons, always shown (020-fix-7); a
// conflict as a DecisionCard. Everything stays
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
    DecisionCard *card() const { return m_card; }
    QString lineText() const; // the task line as shown

signals:
    // "Show": open this folder in the active pane.
    void showFolder(const QString &folder);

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
    DecisionCard *m_card = nullptr;
    QString m_conflictKey; // the conflict shown, so a new one rebuilds the card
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
