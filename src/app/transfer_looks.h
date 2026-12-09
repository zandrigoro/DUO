#pragma once

#include <QColor>
#include <QPalette>
#include <QWidget>

class QPainter;

namespace duo::app {

// The colours of the transfers (task 021, from the approved mockup), for the dark or the light
// theme of `palette`.
struct TransferColors
{
    explicit TransferColors(const QPalette &palette);

    QColor running;  // the bar of a task that works or waits
    QColor done;     // the bar of a finished one
    QColor failed;   // the bar of one with failures, or that did not start
    QColor track;    // under the bars
    QColor bad;      // red text
    QColor waiting;  // orange text: an answer is needed
    QColor forGood;  // "буде видалено назавжди"
    QColor notDone;  // the groups of "Подробиці" that were not copied
    QColor quiet;    // grey text
};

// A check box painted by us: the tick of the Windows 11 style is a font glyph that DUO's thin
// title-bar fonts hide (see menu_check_style.h), and a list paints thousands of them.
inline constexpr int kCheckBoxSide = 15;
void paintCheckBox(QPainter *painter, const QRect &box, bool checked, const QPalette &palette);

// One line of plain text, cut with "…" at its right when there is no room; its last `tail`
// characters (a reason) stay whole then, if they fit. It asks for its whole width and takes less. The tooltip has the whole text when it is cut, then toolTip().
class ElidedLabel : public QWidget
{
    Q_OBJECT

public:
    explicit ElidedLabel(QWidget *parent = nullptr);

    void setText(const QString &text, qsizetype tail = 0);
    const QString &text() const { return m_text; }
    void setColor(const QColor &color); // an invalid one: the palette's text colour
    void setClickable(bool clickable);
    bool isCut() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void clicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    bool event(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QString m_text;
    qsizetype m_tail = 0;
    QColor m_color;
    bool m_clickable = false;
};

} // namespace duo::app
