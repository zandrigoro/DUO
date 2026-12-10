#pragma once

#include <QDialog>

#include "duo/core/actions/file_actions.h"

class QAbstractButton;
class QPushButton;

namespace duo::app {

// The question before something is deleted for good (task 022): a disk without a Trash, or
// Shift+Delete. It can lose data, so no button is the default one: Enter does nothing, Escape
// cancels. "Do not ask again", where it is offered, counts only with "Delete for good". Accepted:
// delete.
class DeleteQuestion : public QDialog
{
    Q_OBJECT

public:
    DeleteQuestion(const core::DeleteRequest &request, QWidget *parent);

    bool doNotAskAgain() const;
    QPushButton *deleteButton() const { return m_delete; }
    QPushButton *cancelButton() const { return m_cancel; }
    QAbstractButton *checkBox() const { return m_again; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    QAbstractButton *m_again = nullptr;
    QPushButton *m_delete = nullptr;
    QPushButton *m_cancel = nullptr;
};

} // namespace duo::app
