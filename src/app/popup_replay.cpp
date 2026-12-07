#include "popup_replay.h"

#include <QApplication>
#include <QMouseEvent>
#include <QTimer>

namespace duo::app {

namespace {

constexpr int kReplayWindowMs = 500; // the replay comes at once; the filter goes after this

class ReplayDropper : public QObject
{
public:
    explicit ReplayDropper(quint64 timestamp)
        : QObject(qApp)
        , m_timestamp(timestamp)
    {
        qApp->installEventFilter(this);
        QTimer::singleShot(kReplayWindowMs, this, [this] { deleteLater(); });
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
            if (static_cast<QMouseEvent *>(event)->timestamp() == m_timestamp) {
                m_dropped = true;
                return true;
            }
            return false;
        case QEvent::MouseButtonRelease:
            if (m_dropped) {
                deleteLater(); // the click is over
                return true;
            }
            return false;
        default:
            return false;
        }
    }

private:
    quint64 m_timestamp;
    bool m_dropped = false;
};

} // namespace

void dropReplayOf(const QMouseEvent &press)
{
    new ReplayDropper(press.timestamp());
}

} // namespace duo::app
