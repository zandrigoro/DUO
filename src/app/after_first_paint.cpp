#include "after_first_paint.h"

#include <QEvent>
#include <QTimer>
#include <QWidget>

#include <utility>

namespace duo::app {

namespace {

class FirstPaint : public QObject
{
public:
    FirstPaint(QWidget &window, std::function<void()> run)
        : QObject(&window)
        , m_run(std::move(run))
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Paint) {
            watched->removeEventFilter(this);
            // Queued: runs after this paint pass.
            QTimer::singleShot(0, this, [this] {
                m_run();
                deleteLater();
            });
        }
        return false;
    }

private:
    std::function<void()> m_run;
};

} // namespace

void runAfterFirstPaint(QWidget &window, std::function<void()> run)
{
    window.installEventFilter(new FirstPaint(window, std::move(run)));
}

} // namespace duo::app
