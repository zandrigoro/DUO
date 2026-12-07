#pragma once

#include <QLineEdit>

class QLabel;

namespace duo::app {

// The address field of a pane: shows the current folder's full path. A click (or startEditing()
// for Ctrl+L) puts it in edit mode with the whole text selected; Enter sends the text
// (submitted), Esc restores the path (cancelled). Leaving the field restores the path too.
// showError() puts a short message under the field until the next key press.
class AddressField : public QLineEdit
{
    Q_OBJECT

public:
    explicit AddressField(QWidget *parent = nullptr);

    // The folder shown when not editing. While editing, the typed text stays.
    void setPath(const QString &path);
    const QString &path() const { return m_path; }

    void startEditing();
    // Leaves edit mode: the path again, no message.
    void restorePath();
    void showError(const QString &message);
    bool isErrorShown() const;

signals:
    void submitted(const QString &text);
    void cancelled();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    void hideError();

    QString m_path;
    QLabel *m_error = nullptr;
};

} // namespace duo::app
