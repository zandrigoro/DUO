#pragma once

#include <QWidget>

#include "transfer_texts.h"

class QHBoxLayout;
class QPushButton;

namespace duo::app {

class DismissButton;
class ElidedLabel;
class TextLink;

// Digits of one width, where the font has them.
QFont withTabularDigits(QFont font);

// One transfer in columns: what is done | the places and the objects | bytes | percent | time
// left | a button. The panel rows and the status bar both use it, so their columns line up.
class TransferLine : public QWidget
{
    Q_OBJECT

public:
    static constexpr int kMaximumWidth = 860;
    static constexpr int kLeftMargin = 12;  // from the edge of the window, in both places
    static constexpr int kRightMargin = 44; // the corner of the status bar with the toggle

    explicit TransferLine(int buttonHeight, QWidget *parent = nullptr);

    // A task at work has every column and "Скасувати". Where its numbers are empty, a text that
    // would be cut goes on over them.
    void setAtWork(const TransferTexts::Row &row);
    // A finished task has no numbers, only its buttons: "Повторити" if `retry`, and "×".
    void setFinished(const TransferTexts::Row &row, bool retry);

    QPushButton *cancelButton() const { return m_cancel; }
    QPushButton *retryButton() const { return m_retry; }
    DismissButton *dismissButton() const { return m_dismiss; }
    TextLink *detailsLink() const { return m_details; }
    ElidedLabel *what() const { return m_what; }
    // The left edges of the columns on the screen (for the probe).
    QList<int> columnEdges() const;

signals:
    void detailsWanted();
    void cancelClicked();
    void retryClicked();
    void dismissClicked();

protected:
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void setRow(const TransferTexts::Row &row, bool atWork);
    void applyColors();
    void fitNumbers();
    QPushButton *addButton(QHBoxLayout *line, const QString &text);
    ElidedLabel *addCell(QHBoxLayout *line, int width, bool rightAligned);

    TransferTexts::Row m_row;
    bool m_atWork = false;
    ElidedLabel *m_kind = nullptr;
    ElidedLabel *m_what = nullptr;
    TextLink *m_details = nullptr; // " · Подробиці"
    ElidedLabel *m_bytes = nullptr;
    ElidedLabel *m_percent = nullptr;
    ElidedLabel *m_left = nullptr;
    QPushButton *m_cancel = nullptr;
    QPushButton *m_retry = nullptr;
    DismissButton *m_dismiss = nullptr;
};

} // namespace duo::app
