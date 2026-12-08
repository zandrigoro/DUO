#pragma once

#include <QToolButton>

namespace duo::app {

// A small button with a painted sign, in the text colour of the palette: the UI font has no
// such glyphs (a font fallback runs the one-time full font scan before the first paint, about
// +250 ms at start), and the windows11 style draws no arrow type.
// - Arrow: a ▾ (drop-down).
// - Clock: a circle with two hands, "History" at the right of the address field (018-fix-2).
// - UpDown: two chevrons, ⌃ over ⌄, "All tabs" at the end of the tab row (018-fix-2).
class DropArrowButton : public QToolButton
{
public:
    enum class Sign { Arrow, Clock, UpDown };

    explicit DropArrowButton(Sign sign = Sign::Arrow, QWidget *parent = nullptr);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    Sign m_sign;
};

} // namespace duo::app
