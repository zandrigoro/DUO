#pragma once

#include <QTimer>
#include <QToolButton>
#include <QWidget>

class QCheckBox;
class QLineEdit;
class QPainter;
class QRectF;

namespace duo::app {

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
// clears it) and the "in subfolders" tick; task 036 adds "Filters" after the tick. It only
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
