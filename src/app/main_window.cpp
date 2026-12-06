#include "main_window.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStatusBar>
#include <QVBoxLayout>

#include "duo/core/window_metrics.h"

namespace duo::app {

namespace {

constexpr int kStatusBarHeight = 22;
constexpr int kPaneRows = 6;

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("DUO"));

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(createTopBar());
    layout->addWidget(createActionBar());
    layout->addWidget(createPanes(), 1);
    setCentralWidget(central);

    createStatusBar();

    setMinimumSize(core::minimumWindowSize());
    resize(core::defaultWindowSize());
}

QWidget* MainWindow::createTopBar()
{
    auto* bar = new QWidget(this);
    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(4);

    const QString leftGroup[] = {tr("Menu"), tr("Command search"), tr("Workspace"),
                                 tr("Side by side"), tr("Swap")};
    for (const QString& text : leftGroup) {
        layout->addWidget(new QPushButton(text, bar));
    }
    layout->addStretch(1);
    layout->addWidget(new QPushButton(tr("Settings"), bar));
    return bar;
}

QWidget* MainWindow::createActionBar()
{
    auto* bar = new QFrame(this);
    bar->setFrameShape(QFrame::StyledPanel);
    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(8, 4, 8, 4);
    layout->addWidget(new QLabel(tr("Action bar"), bar));
    layout->addStretch(1);
    return bar;
}

QWidget* MainWindow::createPanes()
{
    auto* panes = new QWidget(this);
    auto* layout = new QHBoxLayout(panes);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);
    layout->addWidget(createPane(tr("Left pane")), 1);
    layout->addWidget(createPane(tr("Right pane")), 1);
    return panes;
}

QWidget* MainWindow::createPane(const QString& title)
{
    auto* pane = new QFrame(this);
    pane->setFrameShape(QFrame::StyledPanel);
    pane->setBackgroundRole(QPalette::Base);
    pane->setAutoFillBackground(true);
    pane->setMinimumWidth(core::minimumPaneWidth());

    auto* layout = new QVBoxLayout(pane);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->setSpacing(6);

    auto* header = new QLabel(title, pane);
    QFont headerFont = header->font();
    headerFont.setBold(true);
    header->setFont(headerFont);
    layout->addWidget(header);

    for (int row = 1; row <= kPaneRows; ++row) {
        layout->addWidget(new QLabel(tr("Row %1").arg(row), pane));
    }
    layout->addStretch(1);
    return pane;
}

void MainWindow::createStatusBar()
{
    QStatusBar* bar = statusBar();
    bar->setSizeGripEnabled(false);
    bar->setFixedHeight(kStatusBarHeight);
    auto* message = new QLabel(tr("Ready"), bar);
    auto* transfers = new QLabel(tr("Transfers"), bar);
    message->setContentsMargins(6, 0, 6, 0);
    transfers->setContentsMargins(6, 0, 6, 0);
    bar->addWidget(message, 1);
    bar->addPermanentWidget(transfers);
}

} // namespace duo::app
