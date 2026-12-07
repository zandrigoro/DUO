#pragma once

#include <QLineEdit>

class QLabel;

namespace duo::app {

class SegmentBar;

// The address field of a pane. Two looks:
// - segments (default): the path as clickable segments with drop-down arrows (SegmentBar,
//   laid over the text); a press on the empty part right of them starts editing;
// - edit: the current folder's full path as text. startEditing() (Ctrl+L) or that press
//   selects the whole text; Enter sends the text (submitted), Esc restores the path
//   (cancelled). Leaving the field restores the path and the segments.
// Without segments (a tab that shows no folder) the text is shown.
// showError() puts a short message under the field until the next key press.
class AddressField : public QLineEdit
{
    Q_OBJECT

public:
    explicit AddressField(QWidget *parent = nullptr);

    // The folder shown when not editing. While editing, the typed text stays.
    void setPath(const QString &path);
    const QString &path() const { return m_path; }
    // The shown names of the segments, from the root to the current folder.
    void setSegments(const QStringList &names);
    SegmentBar *segmentBar() const { return m_segments; }
    // The segments look is shown (not editing).
    bool isShowingSegments() const;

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
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void moveEvent(QMoveEvent *event) override;

private:
    void hideError();
    void updateSegmentsLook();

    QString m_path;
    QLabel *m_error = nullptr;
    SegmentBar *m_segments = nullptr;
};

} // namespace duo::app
