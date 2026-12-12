#pragma once

#include <QList>
#include <QTimer>
#include <QToolButton>
#include <QWidget>

class QCheckBox;
class QHBoxLayout;
class QLineEdit;
class QPainter;
class QRectF;

namespace duo::app {

struct FilterChip;
class FilterChips;
class FiltersButton;

// A check box square in `rect`: filled with the accent colour and a painted tick when ticked,
// else an empty square (no glyph of the windows11 style, see TickStyle in search_row.cpp).
void paintTickBox(QPainter &painter, const QRect &rect, const QPalette &palette, bool ticked, bool enabled = true);
// Gives a check box DUO's tick (a ticked box drawn by paintTickBox).
void useTickStyle(QCheckBox *box);

// A magnifying glass drawn in `color` inside `box` (no emoji, no symbol font: the GDI font
// engine draws no colour emoji). For the lens button, the tab of search results and the field.
void paintLens(QPainter &painter, const QRectF &box, const QColor &color);

// The lens button at the right end of a pane's address row (task 035). Checkable: looks
// pressed while the search row is shown.
class SearchButton : public QToolButton
{
    Q_OBJECT

public:
    explicit SearchButton(QWidget *parent = nullptr);

    // Shows the state: checked, and the tooltip (with the shortcut) of what a press does.
    void setRowShown(bool shown, const QString &shortcut);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

// The search row of a pane, under the address row: the name field ("Filter by name", ✕ inside
// clears it), the "in subfolders" tick, the "Filters" button and the chips of the filters set
// (task 036). It only
// shows what it is given and reports the user's keys; the pane passes them to Core.
// Keys in the field: Esc clears it, Esc in an empty field asks to give the keyboard back to
// the list (leaveRequested), Enter asks the same with the cursor on the first row
// (enterRequested), Ins switches the tick.
class SearchRow : public QWidget
{
    Q_OBJECT

public:
    explicit SearchRow(QWidget *parent = nullptr);

    QLineEdit *field() const { return m_field; }
    QCheckBox *subfoldersBox() const { return m_subfolders; }
    FiltersButton *filtersButton() const { return m_filters; }
    FilterChips *chips() const { return m_chips; }
    void setChips(const QList<FilterChip> &chips);

    // Shows the text and the tick without reporting them back.
    void setState(const QString &text, bool inSubfolders);

signals:
    void textEdited(const QString &text);
    void subfoldersToggled(bool on);
    void enterRequested();
    void leaveRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QLineEdit *m_field = nullptr;
    QCheckBox *m_subfolders = nullptr;
    FiltersButton *m_filters = nullptr;
    FilterChips *m_chips = nullptr;
    QHBoxLayout *m_layout = nullptr;
};

// A small turning circle while a search runs (the pane status bar).
class Spinner : public QWidget
{
    Q_OBJECT

public:
    explicit Spinner(QWidget *parent = nullptr);

    void setSpinning(bool spinning);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QTimer m_timer;
    int m_angle = 0;
};

} // namespace duo::app
