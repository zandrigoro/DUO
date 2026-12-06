#pragma once

#include <QObject>

#include <memory>

class QThread;
class QWidget;

namespace duo::app {

// Windows only; does nothing on other systems.
//
// Qt 6.12 redraws an image of its own title bar on every window state change
// (QWindowsWindow::updateCustomTitlebar), even when the window uses the system title bar.
// It asks for the icon font ("Segoe Fluent Icons", Windows 10: "Segoe MDL2 Assets") at
// QFont::Thin. That font has no Thin style, so the match is not exact, and Qt then reads
// every installed font once per process (QWindowsFontDatabase::populateFamilyAliases).
// With the GDI font engine (see main.cpp) and ~1500 fonts this took ~0.7 s inside the
// first WM_SIZE of a maximize, and Windows showed the new window area black meanwhile.
//
// FontWarmup does the same font lookup once in a background thread, right after the first
// paint of the window, so the UI thread does not do it later. It waits for that thread
// when destroyed.
class FontWarmup final : public QObject
{
public:
    explicit FontWarmup(QWidget& window);
    ~FontWarmup() override;

    FontWarmup(const FontWarmup&) = delete;
    FontWarmup& operator=(const FontWarmup&) = delete;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void start();

    std::unique_ptr<QThread> m_thread;
};

} // namespace duo::app
