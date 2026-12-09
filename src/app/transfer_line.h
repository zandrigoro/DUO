#pragma once

#include <QWidget>

#include "transfer_texts.h"

class QHBoxLayout;
class QLabel;
class QPushButton;

namespace duo::app {

class ElidedLabel;

// The state of a transfer as a dot of 8 px: blue running, orange waiting, green done, red failed.
class StateDot : public QWidget
{
public:
    static constexpr int kSide = 8;

    explicit StateDot(QWidget *parent = nullptr);
    void setState(TransferTexts::State state);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    TransferTexts::State m_state = TransferTexts::State::Idle;
};

// Digits of one width, where the font has them.
QFont withTabularDigits(QFont font);

// One transfer in columns: dot and what is done | objects and route | bytes | percent | time
// left | a button. The panel rows and the status bar both use it, so their columns line up.
class TransferLine : public QWidget
{
    Q_OBJECT

public:
    static constexpr int kMaximumWidth = 860;
    static constexpr int kLeftMargin = 12;  // from the edge of the window, in both places
    static constexpr int kRightMargin = 44; // the corner of the status bar with the toggle

    explicit TransferLine(int buttonHeight, QWidget *parent = nullptr);

    // `button`: its text; empty: none. A task at work keeps all the columns. Where they are empty,
    // or the task is finished, a text that would be cut goes on over them.
    void setRow(const TransferTexts::Row &row, bool atWork, const QString &button);

    QPushButton *button() const { return m_button; }
    QLabel *detailsLink() const { return m_details; }
    ElidedLabel *what() const { return m_what; }
    // The left edges of the columns on the screen (for the probe).
    QList<int> columnEdges() const;

signals:
    void detailsWanted();
    void buttonClicked();

protected:
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void applyColors();
    void fitText();
    ElidedLabel *addCell(QHBoxLayout *line, int width, bool rightAligned);

    TransferTexts::Row m_row;
    bool m_atWork = false;
    StateDot *m_dot = nullptr;
    QWidget *m_kindCell = nullptr;
    ElidedLabel *m_kind = nullptr;
    ElidedLabel *m_what = nullptr;
    QLabel *m_details = nullptr; // " · Подробиці"
    ElidedLabel *m_bytes = nullptr;
    ElidedLabel *m_percent = nullptr;
    ElidedLabel *m_left = nullptr;
    QPushButton *m_button = nullptr;
    QWidget *m_buttonCell = nullptr;
};

} // namespace duo::app
