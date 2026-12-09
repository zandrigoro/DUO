#pragma once

#include <QColor>
#include <QPalette>
#include <QWidget>

#include "text_fit.h"

class QPainter;

namespace duo::app {

// The colours of the transfers (task 021, from the approved mockup), for the dark or the light
// theme of `palette`.
struct TransferColors
{
    explicit TransferColors(const QPalette &palette);

    QColor running;  // the bar of a task that works or waits
    QColor failed;   // the bar of one with failures
    QColor track;    // under the bars
    QColor bad;      // red text
    QColor badRest;     // the reason after it
    QColor waitingRest; // and after the orange one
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
    void setHeadColor(const QColor &color); // of the strong part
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
};

} // namespace duo::app
