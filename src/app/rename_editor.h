#pragma once

#include <QLineEdit>
#include <QPersistentModelIndex>
#include <QPointer>

#include <functional>

class QAbstractItemView;
class QLabel;

namespace duo::app {

// The editor of a name, in its place in the table or the icons (task 022): over the name, as
// wide as the text needs, with a small red line under it (over it at the bottom of the list)
// while the name is wrong. Nothing in the window changes its height. It stays on its item when
// the list scrolls or changes, and goes away when the item does.
//
// Enter asks to finish (submitted); a wrong name only keeps the red line. Escape cancels. A
// click anywhere else and the keyboard moving away finish too (left). A menu or another
// window in front does not end the edit.
//
// The name of a new file (task 034) has no item yet: the editor stands in a placeholder row above
// the rows (SelectingView::showPlaceholderRow()) until the file is made.
class RenameEditor : public QLineEdit
{
    Q_OBJECT

public:
    // The text of the red line for a name; empty: the name is good.
    using Check = std::function<QString(const QString &name)>;
    // The place of the drawn name in the viewport (in the placeholder row: in that row).
    using NameRect = std::function<QRect(const QModelIndex &index)>;
    // What is selected at the start.
    enum class Select {
        Base,      // F2: the name without its extension; the whole name of a folder
        Extension, // Shift+F2: the extension without its dot; without one, the cursor at the end
    };

    RenameEditor(QAbstractItemView *view, const QModelIndex &index, const QString &name, bool isFolder,
                 bool centred, NameRect nameRect, Check check, Select select = Select::Base);
    // In the placeholder row `row` (a child of `view`), for a file that does not exist yet.
    RenameEditor(QAbstractItemView *view, QWidget *row, const QString &name, NameRect nameRect, Check check);

    QString originalName() const { return m_name; }
    QString error() const; // the red line; empty when it is not shown
    QLabel *errorLine() const { return m_error; }
    void showError(const QString &text);
    // As if the user clicked elsewhere.
    void leave();
    // Removes the editor; the keyboard goes back to the list when the editor had it.
    void finish();
    bool isFinished() const { return m_finished; }

signals:
    void submitted(const QString &name);
    // The edit ended without Enter or Escape; error() says whether the name is wrong.
    void left(const QString &name);
    // finish(): the editor is going away.
    void finished();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    bool focusNextPrevChild(bool) override { return false; }

private:
    void setUp(const QString &name, bool isFolder, Select select);
    void place();

    QPointer<QAbstractItemView> m_view;
    QPointer<QWidget> m_row; // the placeholder row; nullptr for an item
    QPersistentModelIndex m_index;
    QString m_name;
    bool m_centred;
    NameRect m_nameRect;
    Check m_check;
    QLabel *m_error = nullptr;
    bool m_finished = false;
};

} // namespace duo::app
