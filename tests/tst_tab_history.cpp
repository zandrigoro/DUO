#include <QTest>

#include "duo/core/targets/tab_history.h"

using namespace duo::core;

namespace {

Target folder(const char *path)
{
    return FolderTarget{QString::fromUtf8(path)};
}

QString currentPath(const TabHistory &history)
{
    return history.current().as<FolderTarget>()->path;
}

} // namespace

class TestTabHistory : public QObject
{
    Q_OBJECT

private slots:
    void startsWithOneEntry()
    {
        const TabHistory history(folder("/a"));
        QCOMPARE(currentPath(history), QStringLiteral("/a"));
        QVERIFY(!history.canGoBack());
        QVERIFY(!history.canGoForward());
    }

    void backAndForward()
    {
        TabHistory history(folder("/a"));
        QVERIFY(history.navigate(folder("/b")));
        QVERIFY(history.navigate(folder("/c")));
        QCOMPARE(history.backCount(), 2);

        QVERIFY(history.goBack());
        QCOMPARE(currentPath(history), QStringLiteral("/b"));
        QVERIFY(history.goBack());
        QCOMPARE(currentPath(history), QStringLiteral("/a"));
        QVERIFY(!history.goBack());
        QCOMPARE(currentPath(history), QStringLiteral("/a"));
        QCOMPARE(history.forwardCount(), 2);

        QVERIFY(history.goForward());
        QVERIFY(history.goForward());
        QCOMPARE(currentPath(history), QStringLiteral("/c"));
        QVERIFY(!history.goForward());
    }

    void newNavigationCutsForwardEntries()
    {
        TabHistory history(folder("/a"));
        history.navigate(folder("/b"));
        history.navigate(folder("/c"));
        history.goBack();
        history.goBack();

        QVERIFY(history.navigate(folder("/d")));
        QCOMPARE(currentPath(history), QStringLiteral("/d"));
        QVERIFY(!history.canGoForward());
        QCOMPARE(history.backCount(), 1);
        QVERIFY(history.goBack());
        QCOMPARE(currentPath(history), QStringLiteral("/a"));
    }

    void sameTargetAddsNothing()
    {
        TabHistory history(folder("/a/b"));
        QVERIFY(!history.navigate(folder("/a/b")));
        QVERIFY(!history.navigate(folder("/a/b/")));
        QVERIFY(!history.navigate(folder("/a/./b")));
        QCOMPARE(history.backCount(), 0);
        // Same path, other kind: a new entry.
        QVERIFY(history.navigate(SearchTarget{QStringLiteral("/a/b"), QStringLiteral("x")}));
        QCOMPARE(history.backCount(), 1);
    }

    void backSeveralStepsAndBackList()
    {
        TabHistory history(folder("/a"));
        history.navigate(folder("/b"));
        history.navigate(folder("/c"));
        history.navigate(folder("/d"));
        const std::vector<Target> back = history.backTargets();
        QCOMPARE(back.size(), std::size_t(3));
        QCOMPARE(back[0].as<FolderTarget>()->path, QStringLiteral("/c")); // newest first
        QCOMPARE(back[2].as<FolderTarget>()->path, QStringLiteral("/a"));

        QVERIFY(!history.goBack(4));
        QVERIFY(!history.goBack(0));
        QCOMPARE(currentPath(history), QStringLiteral("/d"));
        QVERIFY(history.goBack(2));
        QCOMPARE(currentPath(history), QStringLiteral("/b"));
        QCOMPARE(history.forwardCount(), 2);
        QCOMPARE(history.backTargets().size(), std::size_t(1));
    }

    void sameTargetDoesNotCutForward()
    {
        TabHistory history(folder("/a"));
        history.navigate(folder("/b"));
        history.goBack();
        QVERIFY(!history.navigate(folder("/a")));
        QVERIFY(history.canGoForward());
    }
};

QTEST_GUILESS_MAIN(TestTabHistory)
#include "tst_tab_history.moc"
