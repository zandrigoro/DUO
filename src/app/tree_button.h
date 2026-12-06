#pragma once

#include <QToolButton>

namespace duo::app {

// The tree toggle ☷ at the left end of the pane's navigation row. Checkable: looks pressed
// while the tree is shown. The tooltip says what a press does. The glyph (a small branch) is
// drawn here in the text colour, like the view mode button: no symbol font is needed.
class TreeButton : public QToolButton
{
    Q_OBJECT

public:
    explicit TreeButton(QWidget *parent = nullptr);

    // Shows the tree state: checked and the tooltip.
    void setTreeShown(bool shown);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

} // namespace duo::app
