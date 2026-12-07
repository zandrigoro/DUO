#pragma once

#include <QToolButton>

namespace duo::app {

// A button of the pane's navigation row: back ←, forward → or up ↑. The arrow is drawn here
// in the text colour (greyed when disabled), like the tree button: no symbol font is needed.
// It stays in place when disabled, so the address field never moves.
class NavigationButton : public QToolButton
{
    Q_OBJECT

public:
    enum class Arrow {
        Left,
        Right,
        Up,
    };

    NavigationButton(Arrow arrow, QWidget *parent = nullptr);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    Arrow m_arrow;
};

} // namespace duo::app
