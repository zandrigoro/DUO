#include <QTemporaryDir>
#include <QTest>

#include "duo/core/targets/target_comparer.h"
#include "test_support.h"

using namespace duo::core;
using duo::tests::isLinux;
using duo::tests::isMacOS;
using duo::tests::isWindows;
using duo::tests::makeSymbolicLink;

namespace {

TargetComparer withCase(Qt::CaseSensitivity cs)
{
    return TargetComparer([cs](const QString &) { return cs; }, TargetComparer::LinkMode::Keep);
}

Target folder(const QString &path)
{
    return FolderTarget{path};
}

// "Café" written with a precomposed é (NFC) and with e + combining accent (NFD).
const QString kCafeNfc = QStringLiteral("/data/Caf") + QChar(0x00E9);
const QString kCafeNfd = QStringLiteral("/data/Cafe") + QChar(0x0301);

} // namespace

class TestTargetComparer : public QObject
{
    Q_OBJECT

private slots:
    void trailingSeparatorsDoNotMatter()
    {
        const auto &c = TargetComparer::standard();
        QVERIFY(c.pathsEqual(QStringLiteral("/home/user/docs"), QStringLiteral("/home/user/docs/")));
        QVERIFY(c.pathsEqual(QStringLiteral("/home/user/docs"), QStringLiteral("/home/user/docs//")));
        QVERIFY(c.pathsEqual(QStringLiteral("/"), QStringLiteral("/")));
        QCOMPARE(c.normalizedPath(QStringLiteral("/")), QStringLiteral("/"));
    }

    void dotAndDotDotAreResolved()
    {
        const auto &c = TargetComparer::standard();
        QVERIFY(c.pathsEqual(QStringLiteral("/home/user/docs"), QStringLiteral("/home/./user/docs")));
        QVERIFY(c.pathsEqual(QStringLiteral("/home/user/docs"), QStringLiteral("/home/user/x/../docs")));
        QVERIFY(c.pathsEqual(QStringLiteral("/home/user"), QStringLiteral("/home/user/docs/..")));
        QVERIFY(!c.pathsEqual(QStringLiteral("/home/user"), QStringLiteral("/home/user/docs")));
    }

    void firstSegmentBelow()
    {
        const auto insensitive = withCase(Qt::CaseInsensitive);
        const auto sensitive = withCase(Qt::CaseSensitive);
        QCOMPARE(sensitive.firstSegmentBelow(QStringLiteral("/a"), QStringLiteral("/a/b/c")),
                 QStringLiteral("b"));
        QCOMPARE(sensitive.firstSegmentBelow(QStringLiteral("/a/"), QStringLiteral("/a/b")),
                 QStringLiteral("b"));
        QCOMPARE(sensitive.firstSegmentBelow(QStringLiteral("/"), QStringLiteral("/usr/lib")),
                 QStringLiteral("usr"));
        QCOMPARE(sensitive.firstSegmentBelow(QStringLiteral("C:/"), QStringLiteral("C:/Windows")),
                 QStringLiteral("Windows"));
        QCOMPARE(insensitive.firstSegmentBelow(QStringLiteral("/A"), QStringLiteral("/a/B/c")),
                 QStringLiteral("B"));
        QVERIFY(sensitive.firstSegmentBelow(QStringLiteral("/A"), QStringLiteral("/a/b")).isEmpty());
        QVERIFY(sensitive.firstSegmentBelow(QStringLiteral("/a"), QStringLiteral("/a")).isEmpty());
        QVERIFY(sensitive.firstSegmentBelow(QStringLiteral("/a"), QStringLiteral("/ab/c")).isEmpty());
        QVERIFY(sensitive.firstSegmentBelow(QStringLiteral("/a/b"), QStringLiteral("/a")).isEmpty());
        QCOMPARE(sensitive.firstSegmentBelow(QStringLiteral("/data"), kCafeNfd + QStringLiteral("/x")),
                 QStringLiteral("Caf") + QChar(0x00E9)); // NFC
    }

    void caseRuleIsUsed()
    {
        QVERIFY(withCase(Qt::CaseInsensitive).pathsEqual(QStringLiteral("/Data/Report"), QStringLiteral("/data/REPORT")));
        QVERIFY(!withCase(Qt::CaseSensitive).pathsEqual(QStringLiteral("/Data/Report"), QStringLiteral("/data/REPORT")));
        QVERIFY(withCase(Qt::CaseInsensitive).pathsEqual(QStringLiteral("/Документи"), QStringLiteral("/документи")));
    }

    void caseRuleIsAPerPathRule()
    {
        // Sensitive under /cs, insensitive elsewhere: a disk-aware rule can be plugged in later.
        const TargetComparer c(
            [](const QString &path) {
                return path.startsWith(QStringLiteral("/cs")) ? Qt::CaseSensitive : Qt::CaseInsensitive;
            },
            TargetComparer::LinkMode::Keep);
        QVERIFY(!c.pathsEqual(QStringLiteral("/cs/A"), QStringLiteral("/cs/a")));
        QVERIFY(c.pathsEqual(QStringLiteral("/ci/A"), QStringLiteral("/ci/a")));
    }

    void defaultCaseRuleOnWindowsAndMac()
    {
        if (isLinux())
            QSKIP("Windows and macOS only");
        QVERIFY(TargetComparer::standard().pathsEqual(QStringLiteral("/Users/Me/Docs"), QStringLiteral("/users/me/docs")));
    }

    void defaultCaseRuleOnLinux()
    {
        if (!isLinux())
            QSKIP("Linux only");
        QVERIFY(!TargetComparer::standard().pathsEqual(QStringLiteral("/home/Me"), QStringLiteral("/home/me")));
    }

    void windowsSeparatorsAndDrives()
    {
        if (!isWindows())
            QSKIP("Windows only");
        const auto &c = TargetComparer::standard();
        QVERIFY(c.pathsEqual(QStringLiteral("C:\\Users\\Me"), QStringLiteral("C:/Users/Me")));
        QVERIFY(c.pathsEqual(QStringLiteral("C:\\Users\\Me\\"), QStringLiteral("c:/users/me")));
        QVERIFY(c.pathsEqual(QStringLiteral("C:\\"), QStringLiteral("C:/")));
        QVERIFY(c.pathsEqual(QStringLiteral("\\\\server\\share\\dir"), QStringLiteral("//server/share/dir/")));
        QVERIFY(!c.pathsEqual(QStringLiteral("C:/Users"), QStringLiteral("D:/Users")));
    }

    void backslashIsANameCharacterOnUnix()
    {
        if (isWindows())
            QSKIP("Unix only");
        QVERIFY(!TargetComparer::standard().pathsEqual(QStringLiteral("/a\\b"), QStringLiteral("/a/b")));
    }

    void unicodeNfcAndNfdAreEqual()
    {
        QVERIFY(kCafeNfc != kCafeNfd);
        QVERIFY(TargetComparer::standard().pathsEqual(kCafeNfc, kCafeNfd));
        QVERIFY(withCase(Qt::CaseSensitive).pathsEqual(kCafeNfc, kCafeNfd));
    }

    void folderAndFileKinds()
    {
        const auto &c = TargetComparer::standard();
        QVERIFY(c.equals(folder(QStringLiteral("/a/b")), folder(QStringLiteral("/a/b/"))));
        QVERIFY(c.equals(Target(FileTarget{QStringLiteral("/a/b.txt")}), Target(FileTarget{QStringLiteral("/a/./b.txt")})));
        // Same path, different kind: not the same target.
        QVERIFY(!c.equals(folder(QStringLiteral("/a/b")), Target(FileTarget{QStringLiteral("/a/b")})));
    }

    void searchKind()
    {
        const auto &c = TargetComparer::standard();
        const Target a = SearchTarget{QStringLiteral("/data/"), QStringLiteral("report")};
        QVERIFY(c.equals(a, Target(SearchTarget{QStringLiteral("/data"), QStringLiteral("report")})));
        QVERIFY(!c.equals(a, Target(SearchTarget{QStringLiteral("/data"), QStringLiteral("Report")})));
        QVERIFY(!c.equals(a, Target(SearchTarget{QStringLiteral("/other"), QStringLiteral("report")})));
        QVERIFY(!c.equals(a, folder(QStringLiteral("/data"))));
    }

    void collectionKind()
    {
        const auto &c = TargetComparer::standard();
        const QUuid id = QUuid::createUuid();
        QVERIFY(c.equals(Target(CollectionTarget{id}), Target(CollectionTarget{id})));
        QVERIFY(!c.equals(Target(CollectionTarget{id}), Target(CollectionTarget{QUuid::createUuid()})));
    }

    void applicationKind()
    {
        const auto &c = TargetComparer::standard();
        const Target a = ApplicationTarget{QStringLiteral("/bin/app"), {QStringLiteral("-a"), QStringLiteral("x y")}};
        QVERIFY(c.equals(a, Target(ApplicationTarget{QStringLiteral("/bin/./app"), {QStringLiteral("-a"), QStringLiteral("x y")}})));
        QVERIFY(!c.equals(a, Target(ApplicationTarget{QStringLiteral("/bin/app"), {QStringLiteral("-a")}})));
        QVERIFY(!c.equals(a, Target(ApplicationTarget{QStringLiteral("/bin/app"), {QStringLiteral("-A"), QStringLiteral("x y")}})));
        QVERIFY(c.equals(Target(ApplicationTarget{QStringLiteral("/bin/app"), {}}),
                         Target(ApplicationTarget{QStringLiteral("/bin/app"), {}})));
    }

    void urlKind()
    {
        const auto &c = TargetComparer::standard();
        auto url = [](const char *text) { return Target(UrlTarget{QUrl(QString::fromUtf8(text))}); };
        QVERIFY(c.equals(url("https://example.com/Path"), url("HTTPS://Example.COM/Path")));
        QVERIFY(c.equals(url("https://example.com/a/./b"), url("https://example.com/a/b")));
        QVERIFY(!c.equals(url("https://example.com/Path"), url("https://example.com/path")));
        QVERIFY(!c.equals(url("https://example.com/a?x=1"), url("https://example.com/a?x=2")));
        QVERIFY(!c.equals(url("https://example.com/"), url("http://example.com/")));
    }

    void standardComparerDoesNotFollowLinks()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("real")));
        const QString real = dir.filePath(QStringLiteral("real"));
        const QString link = dir.filePath(QStringLiteral("link"));
        if (!makeSymbolicLink(real, link))
            QSKIP("This OS account cannot create symbolic links");

        QVERIFY(!TargetComparer::standard().pathsEqual(link, real));
    }

    void resolvingComparerFollowsLinks()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(QDir(dir.path()).mkpath(QStringLiteral("real/sub")));
        const QString real = dir.filePath(QStringLiteral("real"));
        const QString link = dir.filePath(QStringLiteral("link"));
        if (!makeSymbolicLink(real, link))
            QSKIP("This OS account cannot create symbolic links");

        const auto &c = TargetComparer::resolvingLinks();
        QVERIFY(c.pathsEqual(link, real));
        QVERIFY(c.pathsEqual(link + QStringLiteral("/sub"), real + QStringLiteral("/sub/")));
        // A path below the link that does not exist yet still resolves through the link.
        QVERIFY(c.pathsEqual(link + QStringLiteral("/missing"), real + QStringLiteral("/missing")));
        QVERIFY(c.equals(folder(link), folder(real)));
        QVERIFY(!c.pathsEqual(link, dir.path()));
    }

    void linkLoopDoesNotHang()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString a = dir.filePath(QStringLiteral("a"));
        const QString b = dir.filePath(QStringLiteral("b"));
        if (!makeSymbolicLink(b, a) || !makeSymbolicLink(a, b))
            QSKIP("This OS account cannot create symbolic links");

        const auto &c = TargetComparer::resolvingLinks();
        QVERIFY(c.pathsEqual(a, a));
        QVERIFY(c.pathsEqual(a + QStringLiteral("/x"), a + QStringLiteral("/x")));
        QVERIFY(!c.pathsEqual(a, b));
    }
};

QTEST_GUILESS_MAIN(TestTargetComparer)
#include "tst_target_comparer.moc"
