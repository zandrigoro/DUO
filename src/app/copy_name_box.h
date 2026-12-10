#pragma once

#include <QFrame>

#include <functional>

class QLabel;
class QLineEdit;
class QPushButton;

namespace duo::app {

// F5 when both panes show the same folder (task 024): a small box over the top of the list asks
// for the name of the copy. Enter copies, Escape cancels; a wrong name says why in red, in the
// place of the hint, and Enter does nothing. It lies over `area`, so nothing in the pane moves.
class CopyNameBox : public QFrame
{
    Q_OBJECT

public:
    // Why a name is wrong; empty: it is good.
    using Check = std::function<QString(const QString &name)>;

    // `source`: the object that is copied; `name`: the name offered.
    CopyNameBox(QWidget *area, const QString &source, const QString &name, bool isFolder, Check check);

    const QString &source() const { return m_source; }
    QLineEdit *edit() const { return m_edit; }
    QPushButton *copyButton() const { return m_copy; }
    QPushButton *cancelButton() const { return m_cancel; }
    QString error() const; // empty: the name is good

signals:
    void submitted(const QString &name);
    void cancelled();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void place();
    void check();
    void submit();

    QString m_source;
    Check m_check;
    QLineEdit *m_edit = nullptr;
    QLabel *m_hint = nullptr;
    QPushButton *m_copy = nullptr;
    QPushButton *m_cancel = nullptr;
    QString m_error;
};

} // namespace duo::app
