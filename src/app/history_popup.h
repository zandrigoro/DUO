#pragma once

#include <QFrame>
#include <QSet>
#include <QString>

#include <memory>

#include "duo/core/history/history_journal.h"
#include "open_mode.h"

class QLabel;
class QLineEdit;
class QListView;
class QToolButton;

namespace duo::app {

// The history journal list (task 018): the places visited in both panes (Core's
// HistoryListModel), the folder name, then the path in grey, newest first. Two uses:
// - Mode::Journal: the ▾ button at the right of the address field. A popup window under the
//   field, as wide as it: a search field at the top (always, focused at once), the list (one
//   grey line "No history yet" / "Nothing found" when there is nothing to show), and
//   "Clear history…" as a separate item at the bottom. ↑ ↓ PgUp PgDn move, Enter goes there,
//   Esc closes, typing filters. A click outside only closes.
// - Mode::Typing: the list under the address field while the user types a path in it. It is
//   a child of the main window, not a popup window, so the keyboard focus stays in the field;
//   the field passes its keys to handleKey(). No search field, no "Clear history…", hidden
//   when nothing matches; no row is selected until ↓.
// Mouse in both (the open modes of all lists, task 016-fix-2): a plain click goes there in the
// current tab and closes; Ctrl+click or a middle click opens a new tab behind and keeps the
// list open, the row gets a small grey dot; Ctrl+Shift+click or Shift+middle click opens a new
// tab in front and closes. At most about 20 rows high, scrolls. Deletes itself when closed.
class HistoryPopup : public QFrame
{
    Q_OBJECT

public:
    enum class Mode {
        Journal,
        Typing,
    };

    // Journal: `parent` is the widget the popup belongs to. Typing: `parent` is the window the
    // list is shown over.
    HistoryPopup(std::unique_ptr<core::HistoryListModel> model, Mode mode, QWidget *parent);
    ~HistoryPopup() override;

    Mode mode() const { return m_mode; }
    core::HistoryListModel *model() const { return m_model.get(); }
    QLineEdit *searchField() const { return m_search; }
    QListView *listView() const { return m_list; }
    QToolButton *clearButton() const { return m_clear; }
    // The grey line shown instead of the rows ("No history yet", "Nothing found").
    QLabel *messageLabel() const { return m_message; }

    // Shows the list with its top-left corner at `globalTopLeft`, `width` wide (at least the
    // drop-down minimum).
    void showAt(const QPoint &globalTopLeft, int width);
    // Typing: filters by the typed text; hides the list when nothing matches, shows it again
    // when something does.
    void setTypedText(const QString &text);

    // The keys of the list (and, in Typing mode, of the address field): true when used.
    bool handleKey(QKeyEvent *event);

signals:
    // A place was chosen. The list closes first, except for OpenIn::NewTabBehind.
    void activated(const QString &path, duo::app::OpenIn openIn);
    // "Clear history…" was clicked; the popup has closed.
    void clearRequested();
    // The list closed (chosen or not).
    void closed();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    void onSelection(int row);
    void activate(int row, OpenIn openIn = OpenIn::CurrentTab);
    void updateContent();
    void updateSize();

    std::unique_ptr<core::HistoryListModel> m_model;
    Mode m_mode;
    QLineEdit *m_search = nullptr;
    QLabel *m_message = nullptr;
    QListView *m_list = nullptr;
    QFrame *m_line = nullptr;
    QToolButton *m_clear = nullptr;
    QPoint m_position; // global
    int m_width = 0;
    bool m_activated = false;
    int m_pressedRow = -1;
    QSet<QString> m_openedBehind; // paths opened in a tab behind from this open (the dots)
};

} // namespace duo::app
