#pragma once

#include <QToolButton>

namespace duo::app {

// The refresh button ↻ of the pane status bar (left of ▦). During a long read it is the
// Stop button ■ instead. The glyph is drawn here in the text colour of the palette, so it
// follows Light and Dark (no emoji: the GDI font engine draws none).
class RefreshButton : public QToolButton
{
    Q_OBJECT

public:
    explicit RefreshButton(QWidget *parent = nullptr);

    // ↻ "Refresh (<shortcut>)" or ■ "Stop"; sets the glyph, the tooltip and the accessible name.
    void setStopShown(bool stop, const QString &shortcut);
    bool isStopShown() const { return m_stop; }

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    bool m_stop = false;
};

} // namespace duo::app
