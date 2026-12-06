#include <QTest>

#include "duo/core/window_metrics.h"

class TestWindowMetrics : public QObject
{
    Q_OBJECT

private slots:
    void minimumWindowIs780x560()
    {
        QCOMPARE(duo::core::minimumWindowSize(), QSize(780, 560));
    }

    void defaultWindowIs1100x800()
    {
        QCOMPARE(duo::core::defaultWindowSize(), QSize(1100, 800));
    }

    void defaultWindowIsNotBelowMinimum()
    {
        const QSize minimum = duo::core::minimumWindowSize();
        const QSize defaults = duo::core::defaultWindowSize();
        QVERIFY(defaults.width() >= minimum.width());
        QVERIFY(defaults.height() >= minimum.height());
    }

    void twoMinimumPanesFitTheMinimumWidth()
    {
        QCOMPARE(duo::core::minimumPaneWidth(), 380);
        QVERIFY(2 * duo::core::minimumPaneWidth() <= duo::core::minimumWindowSize().width());
    }
};

QTEST_APPLESS_MAIN(TestWindowMetrics)

#include "tst_window_metrics.moc"
