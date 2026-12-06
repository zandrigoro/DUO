#pragma once

#include <QMainWindow>

namespace duo::app {

// Main window skeleton: top bar, action bar, two panes, status bar.
// Placeholders only; the real window shell comes in a later task.
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

private:
    QWidget* createTopBar();
    QWidget* createActionBar();
    QWidget* createPanes();
    QWidget* createPane(const QString& title);
    void createStatusBar();
};

} // namespace duo::app
