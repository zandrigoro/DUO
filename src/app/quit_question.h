#pragma once

#include <QDialog>

class QPushButton;

namespace duo::app {

// The question before DUO closes while transfers work or wait (task 034), in the look of the
// conflict card: the sentence ("Copying is still running: 3.0 GB of 12.0 GB"), then one wide button
// per answer. "Don't close" is the default: Enter and Escape keep DUO open. Accepted: stop and close.
class QuitQuestion : public QDialog
{
    Q_OBJECT

public:
    QuitQuestion(const QString &text, QWidget *parent);

    QPushButton *stopButton() const { return m_stop; }
    QPushButton *keepButton() const { return m_keep; }

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    QPushButton *m_stop = nullptr;
    QPushButton *m_keep = nullptr;
};

} // namespace duo::app
