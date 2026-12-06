#pragma once

#include <QToolButton>

#include "duo/core/model/view_state.h"

namespace duo::app {

// The view mode button ▦ of the pane status bar. Like the layout button (decision
// 2026-12-06), it shows what pressing it gives, not the current mode: a grid of squares for
// "Show as icons", lines for "Show as table". The glyph is drawn here in the text colour of
// the palette, so it follows Light and Dark (no emoji: the GDI font engine draws none).
class ViewModeButton : public QToolButton
{
    Q_OBJECT

public:
    explicit ViewModeButton(QWidget *parent = nullptr);

    // The mode a press gives; sets the glyph, the tooltip and the accessible name.
    void setTarget(core::ViewMode target);
    core::ViewMode target() const { return m_target; }

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    core::ViewMode m_target = core::ViewMode::Icons;
};

} // namespace duo::app
