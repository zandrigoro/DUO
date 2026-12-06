#pragma once

#include <QWidget>

#include "duo/core/layout/window_layout_state.h"

class QLabel;

namespace duo::app {

// One pane with labelled placeholder parts: "Places | Mine", tab row, navigation row,
// body (tree + list) and pane status bar. Shows the Core state of its side; holds no copy.
// A mouse press anywhere in the pane makes it the active pane.
class PaneWidget : public QWidget
{
    Q_OBJECT

public:
    PaneWidget(core::WindowLayoutState &state, core::PaneSide side, QWidget *parent = nullptr);

    // Reads the state again and updates the texts and the active border.
    void refresh();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    QLabel *addPart(QLayout *layout, int stretch = 0);
    bool isActive() const;
    QString sideName() const;

    core::WindowLayoutState &m_state;
    core::PaneSide m_side;
    QLabel *m_places = nullptr;
    QLabel *m_tabs = nullptr;
    QLabel *m_navigation = nullptr;
    QLabel *m_tree = nullptr;
    QLabel *m_list = nullptr;
    QLabel *m_status = nullptr;
};

} // namespace duo::app
