#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include "duo/core/platform/not_implemented_error.h"
#include "duo/core/platform/path_case.h"
#include "duo/core/platform/platform_services.h"
#include "test_support.h"

using namespace duo::core::platform;
using duo::tests::isLinux;
using duo::tests::isMacOS;
using duo::tests::isWindows;
using duo::tests::makeSymbolicLink;
using duo::tests::runWindowsCommand;

namespace {

bool writeFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write("x", 1) == 1;
}

// Runs `call`, expects NotImplementedError naming the feature and this OS.
template <typename Call>
bool throwsNotImplemented(Call call, const QString &feature, QString *message)
{
    try {
        call();
    } catch (const NotImplementedError &error) {
        *message = QString::fromStdString(error.what());
        return error.feature() == feature && error.os() == currentOs();
    }
    return false;
}

} // namespace

class TestPlatform : public QObject
{
    Q_OBJECT

private slots:
    void currentOsMatchesTheBuild()
    {
        const PlatformServices services = PlatformServices::createForCurrentOs();
        QCOMPARE(services.os(), currentOs());
        QCOMPARE(isWindows() + isMacOS() + isLinux(), 1);
    }

    void defaultCaseRulePerOs()
    {
        const Qt::CaseSensitivity expected = isLinux() ? Qt::CaseSensitive : Qt::CaseInsensitive;
        QCOMPARE(defaultPathCaseSensitivity(QStringLiteral("/any")), expected);
    }

    void volumesAreListed()
    {
        const PlatformServices services = PlatformServices::createForCurrentOs();
        const QList<VolumeInfo> volumes = services.volumes().volumes();
        QVERIFY(!volumes.isEmpty());

        bool someReadyWithSize = false;
        for (const VolumeInfo &volume : volumes) {
            QVERIFY(!volume.rootPath.isEmpty());
            QCOMPARE(volume.totalBytes.has_value(), volume.isReady);
            if (volume.isReady && *volume.totalBytes > 0) {
                QVERIFY(*volume.freeBytes >= 0);
                QVERIFY(*volume.freeBytes <= *volume.totalBytes);
                someReadyWithSize = true;
            }
        }
        QVERIFY(someReadyWithSize);
    }

    void attributesOfFileAndFolder()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath(QStringLiteral("plain.txt"));
        QVERIFY(writeFile(file));
        const PlatformServices services = PlatformServices::createForCurrentOs();
        const auto fileAttributes = services.fileAttributes().attributes(file);
        QVERIFY(fileAttributes.has_value());
        QVERIFY(!fileAttributes->isDirectory);
        QVERIFY(!fileAttributes->isHidden);
        QVERIFY(!fileAttributes->isReadOnly);
        QVERIFY(!fileAttributes->isSymbolicLink);

        const auto folderAttributes = services.fileAttributes().attributes(dir.path());
        QVERIFY(folderAttributes.has_value());
        QVERIFY(folderAttributes->isDirectory);

        QVERIFY(!services.fileAttributes().attributes(dir.filePath(QStringLiteral("missing"))).has_value());
    }

    void readOnlyAttribute()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath(QStringLiteral("locked.txt"));
        QVERIFY(writeFile(file));
        QVERIFY(QFile::setPermissions(file, QFile::ReadOwner | QFile::ReadUser));

        const PlatformServices services = PlatformServices::createForCurrentOs();
        const auto attributes = services.fileAttributes().attributes(file);
        QVERIFY(attributes.has_value());
        QVERIFY(attributes->isReadOnly);

        // Let QTemporaryDir delete it.
        QVERIFY(QFile::setPermissions(file, QFile::ReadOwner | QFile::WriteOwner));
    }

    void hiddenAttributeOnUnix()
    {
        if (isWindows())
            QSKIP("Unix only: a dot file is hidden");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath(QStringLiteral(".hidden"));
        QVERIFY(writeFile(file));

        const PlatformServices services = PlatformServices::createForCurrentOs();
        const auto attributes = services.fileAttributes().attributes(file);
        QVERIFY(attributes.has_value());
        QVERIFY(attributes->isHidden);
        QVERIFY(attributes->unixPermissions.has_value());
        QVERIFY(attributes->unixPermissions->testFlag(QFile::ReadOwner));
        QVERIFY(!attributes->isSystem);
        QVERIFY(!attributes->isArchive);
    }

    void windowsAttributes()
    {
        if (!isWindows())
            QSKIP("Windows only");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath(QStringLiteral("marked.txt"));
        QVERIFY(writeFile(file));
        // A dot file is not hidden on Windows.
        const QString dotFile = dir.filePath(QStringLiteral(".dot"));
        QVERIFY(writeFile(dotFile));

        const PlatformServices services = PlatformServices::createForCurrentOs();
        const auto before = services.fileAttributes().attributes(file);
        QVERIFY(before.has_value());
        QVERIFY(before->isArchive); // set by Windows on a new file
        QVERIFY(!before->isSystem);
        QVERIFY(!before->isHidden);
        QVERIFY(!before->unixPermissions.has_value());
        QVERIFY(!services.fileAttributes().attributes(dotFile)->isHidden);

        QVERIFY(runWindowsCommand({QStringLiteral("attrib"), QStringLiteral("+h"), QStringLiteral("+s"),
                                   QStringLiteral("-a"), QDir::toNativeSeparators(file)}));
        const auto after = services.fileAttributes().attributes(file);
        QVERIFY(after.has_value());
        QVERIFY(after->isHidden);
        QVERIFY(after->isSystem);
        QVERIFY(!after->isArchive);
        QVERIFY(runWindowsCommand({QStringLiteral("attrib"), QStringLiteral("-h"), QStringLiteral("-s"),
                                   QDir::toNativeSeparators(file)}));
    }

    void symbolicLinkAttribute()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("real")));
        const QString link = dir.filePath(QStringLiteral("link"));
        if (!makeSymbolicLink(dir.filePath(QStringLiteral("real")), link))
            QSKIP("This OS account cannot create symbolic links");

        const PlatformServices services = PlatformServices::createForCurrentOs();
        const auto attributes = services.fileAttributes().attributes(link);
        QVERIFY(attributes.has_value());
        QVERIFY(attributes->isSymbolicLink);
        QVERIFY(attributes->isDirectory);
    }

    // A Windows shortcut (.lnk) is an ordinary file, not a link (020-fix-4).
    void shortcutIsNotALink()
    {
        if (!duo::tests::isWindows())
            QSKIP("Shortcut files (.lnk) are a Windows thing");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("real")));
        const QString shortcut = dir.filePath(QStringLiteral("real.lnk"));
        QVERIFY(duo::tests::makeWindowsShortcut(dir.filePath(QStringLiteral("real")), shortcut));

        const PlatformServices services = PlatformServices::createForCurrentOs();
        const auto attributes = services.fileAttributes().attributes(shortcut);
        QVERIFY(attributes.has_value());
        QVERIFY(!attributes->isSymbolicLink);
        QVERIFY(!attributes->isDirectory);
    }

    void otherServicesAreExplicitStubs()
    {
        const PlatformServices services = PlatformServices::createForCurrentOs();
        const QString path = QStringLiteral("/nowhere");
        QString message;

        QVERIFY(throwsNotImplemented([&] { services.trash().moveToTrash(path); }, QStringLiteral("Trash"), &message));
        QCOMPARE(message, QStringLiteral("Trash is not implemented yet on %1").arg(osName(currentOs())));

        const QString launcher = QStringLiteral("Open with default app");
        QVERIFY(throwsNotImplemented([&] { services.defaultAppLauncher().openPath(path); }, launcher, &message));
        QVERIFY(throwsNotImplemented([&] { services.defaultAppLauncher().openUrl(QUrl(QStringLiteral("https://example.com"))); }, launcher, &message));
        QVERIFY(throwsNotImplemented([&] { services.fileIcons().iconPng(path, 16); }, QStringLiteral("File icons"), &message));
        const QString credentials = QStringLiteral("Credential store");
        QVERIFY(throwsNotImplemented([&] { services.credentials().save(QStringLiteral("k"), QStringLiteral("s")); }, credentials, &message));
        QVERIFY(throwsNotImplemented([&] { services.credentials().read(QStringLiteral("k")); }, credentials, &message));
        QVERIFY(throwsNotImplemented([&] { services.credentials().remove(QStringLiteral("k")); }, credentials, &message));
        QVERIFY(throwsNotImplemented([&] { services.fileIdentity().identity(path); }, QStringLiteral("File identity"), &message));
        QVERIFY(throwsNotImplemented([&] { services.cloudFileState().state(path); }, QStringLiteral("Cloud file state"), &message));
        QVERIFY(throwsNotImplemented([&] { services.shell().showContextMenu({path}, QPoint(10, 10)); }, QStringLiteral("Shell integration"), &message));
        QVERIFY(message.endsWith(osName(currentOs())));
    }
};

QTEST_GUILESS_MAIN(TestPlatform)
#include "tst_platform.moc"
