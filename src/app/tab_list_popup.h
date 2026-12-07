#pragma once

#include <QFrame>

#include <memory>

#include "duo/core/tabs/tab_list.h"

class QLineEdit;
class QListView;

namespace duo::app {

// The "All tabs" list of a pane (the ▾ button at the right end of the tab row): a popup list
// of the pane's tabs (Core's TabListModel), name and path, the active tab in bold. The same
// look and keys as the address drop-down (FolderPopup): more than about 10 tabs, a search
// field at the top, focused at once; ↑ ↓ move the selection, Enter or a click goes to the
// tab, Esc closes. At most about 20 rows high. Deletes itself when closed.
class TabListPopup : public QFrame
{
    Q_OBJECT

public:
    TabListPopup(std::unique_ptr<core::TabListModel> tabs, QWidget *parent);
    ~TabListPopup() override;

    core::TabListModel *tabs() const { return m_tabs.get(); }
    QLineEdit *searchField() const { return m_search; }
    QListView *listView() const { return m_list; }

    // Shows the popup with its top-right corner at `globalTopRight`.
    void popup(const QPoint &globalTopRight);

signals:
    // A tab was chosen (its place in the row); the popup closes.
    void activated(int tabIndex);
    void closed();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void onSelection(int row);
    void activate(int row);
    void updateSize();
    bool handleKey(QKeyEvent *event);

    std::unique_ptr<core::TabListModel> m_tabs;
    QLineEdit *m_search = nullptr;
    QListView *m_list = nullptr;
    QPoint m_topRight;
    int m_listWidth = 0;
    bool m_activated = false;
};

} // namespace duo::app
