#pragma once

#include <QMenu>

#include "duo/core/list/pane_list.h"

class QLineEdit;

namespace duo::app {

// The column chooser of a table: a search field, then every column but Name with a check box,
// in the tab's order. A click (or Enter, Space) on a column shows or hides it through Core and
// the menu stays open; Esc or a click outside closes it. Typing goes to the search field,
// which filters the list. The check boxes always show Core's state.
class ColumnMenu : public QMenu
{
    Q_OBJECT

public:
    ColumnMenu(core::PaneList &list, QWidget *parent = nullptr);

    QLineEdit *searchField() const { return m_search; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void filter(const QString &text);
    void syncChecks();

    core::PaneList &m_list;
    QLineEdit *m_search = nullptr;
    QList<QAction *> m_columnActions;
    bool m_pressedInside = false;
};

} // namespace duo::app
