#pragma once

#include "duo/core/viewer.h"

#include <QWidget>
#include <memory>

class QComboBox;
class QLabel;
class QPushButton;

namespace duo::app {

class PreviewArea;

class Viewer : public QWidget
{
    Q_OBJECT
public:
    explicit Viewer(QWidget *parent);
    ~Viewer() override;
    void follow(const QString &path, bool folder);
    bool textPainted() const;
    QString path() const { return m_path; }

signals:
    void dismissed();
    void neighbourActivated();
    void openRequested();
    void folderStatus(const QString &text);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void startText(core::Encoding encoding);
    void updateZoom();
    void cancel();
    QString m_path;
    bool m_folder = false;
    std::shared_ptr<std::atomic_bool> m_cancel;
    QLabel *m_name;
    QLabel *m_status;
    QPushButton *m_fit;
    QPushButton *m_actual;
    QPushButton *m_wrap;
    QComboBox *m_encoding;
    QLabel *m_encodingLabel;
    PreviewArea *m_area;
    QWidget *m_card;
    QLabel *m_details;
    QString m_dimensions;
};

} // namespace duo::app
