#pragma once

#include <QToolButton>

namespace duo::app {

// A small ▾ button: "All tabs" at the end of the tab row, "History" at the right edge of the
// address field. The triangle is painted in the text colour of the palette: the UI font has
// no ▾ glyph (its font fallback ran the one-time full font scan before the first paint, about
// +250 ms at start), and the windows11 style draws no arrow type.
class DropArrowButton : public QToolButton
{
public:
    explicit DropArrowButton(QWidget *parent = nullptr);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

} // namespace duo::app
