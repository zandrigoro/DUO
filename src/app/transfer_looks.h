#pragma once

#include <QAbstractButton>
#include <QColor>
#include <QFont>
#include <QPalette>
#include <QWidget>

#include <optional>

#include "text_fit.h"

class QPainter;

namespace duo::app {

// `font`, strong: the state in a line, the names of the choices.
// For "Segoe UI" it asks for the family "Segoe UI Semibold": the same letters, but with the GDI
// fonts (main.cpp) they are not a style of "Segoe UI", and the search for one makes Qt read all the
// installed fonts once. That stopped the window for ~640 ms when the first task ended (task 029).
QFont strongFont(QFont font);

// The colours of the transfers (task 021, from the approved mockup), for the dark or the light
// theme of `palette`.
struct TransferColors
{
    explicit TransferColors(const QPalette &palette);

    QColor running;  // the bar of a task that works or waits
    QColor track;    // under the bars
    QColor bad;      // red text
    QColor waiting;  // orange text: an answer is needed
    QColor forGood;  // "буде видалено назавжди"
    QColor notDone;  // the groups of "Подробиці" that were not copied
    QColor quiet;    // grey text
    QColor choice;   // a choice of a card: its ground and its edge, and the same under the mouse
    QColor choiceLine;
    QColor choiceHot;
    QColor choiceHotLine;
};

// `text` as an underlined link, for a rich text label.
QString transferLink(const QString &text);

// The small icon buttons of the status bar and the panel: nothing but the icon, and a ground
// under the mouse (in the colour of the icon if it has one of its own).
class FlatIconButton : public QAbstractButton
{
public:
    explicit FlatIconButton(QWidget *parent = nullptr);

protected:
    void paintGround(QPainter &painter, const QColor &ground = {});
};

// "×": takes a message away.
class DismissButton : public FlatIconButton
{
public:
    explicit DismissButton(const QString &toolTip, QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
};

// " · Подробиці": an action after a message, in the colour of the text and underlined; blue only
// under the mouse (024-fix-2).
class TextLink : public QAbstractButton
{
public:
    explicit TextLink(const QString &text, QWidget *parent = nullptr);
    QColor color() const;
    QSize sizeHint() const override;

protected:
    bool hitButton(const QPoint &at) const override;
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    int linkLeft() const; // after the " · "
};

// The frame and the ground of a card: rounded, a little lighter than the window.
void paintCard(QWidget *card, bool focused);

// A check box painted by us: the tick of the Windows 11 style is a font glyph that DUO's thin
// title-bar fonts hide (see menu_check_style.h), and a list paints thousands of them.
inline constexpr int kCheckBoxSide = 15;
void paintCheckBox(QPainter *painter, const QRect &box, bool checked, const QPalette &palette);

// One line of plain text. It asks for its whole width and takes less; what it then leaves out:
// text_fit.h. The tooltip has the whole text when it is cut, then toolTip().
class ElidedLabel : public QWidget
{
    Q_OBJECT

public:
    explicit ElidedLabel(QWidget *parent = nullptr);

    void setText(const QString &text) { setText(TextToFit{.text = text}); }
    void setText(const TextToFit &text);
    const QString &text() const { return m_text.text; }
    QString shownText() const; // as it is on the screen
    void setColor(const QColor &color); // an invalid one: the palette's text colour
    void setHeadColor(const QColor &color); // of the head: the part in the accent
    void setHeadFont(const QFont &font);    // else the usual font
    bool isCut() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool event(QEvent *event) override;

private:
    QFont headFont() const;
    int textWidth(const QString &text, qsizetype head) const;
    FittedText fitted() const;

    TextToFit m_text;
    QColor m_color;
    QColor m_headColor;
    std::optional<QFont> m_headFont;
};

} // namespace duo::app
