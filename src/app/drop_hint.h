#pragma once

#include <QWidget>

#include "duo/core/actions/file_drag.h"

namespace duo::app {

// "Перемістити в «Фото»" at the mouse while files are dragged over the window (task 031). A part of
// the window, not a window of its own: it needs no place on the screen (Wayland gives none) and the
// mouse goes through it.
class DropHint : public QWidget
{
    Q_OBJECT

public:
    explicit DropHint(QWidget *window);

    // `mouse` is in the window. `folder`: the name of the folder under the mouse, or empty.
    void showAt(const QPoint &mouse, core::DropEffect effect, const QString &folder);
    QString text() const { return m_text; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    core::DropEffect m_effect = core::DropEffect::None;
    QString m_text;
};

} // namespace duo::app
