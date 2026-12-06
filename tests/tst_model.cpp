#include <QJsonArray>
#include <QJsonDocument>
#include <QTest>

#include "duo/core/model/model_json.h"
#include "duo/core/model/workspace.h"
#include "duo/core/targets/target_comparer.h"

using namespace duo::core;

Q_DECLARE_METATYPE(duo::core::Target)

namespace {

const QUuid kCollectionId = QUuid::fromString(QStringLiteral("{6f1c2a9e-7d1b-4c3e-9a51-2f0c8b7d4e11}"));

ViewState sampleView()
{
    ViewState view;
    view.mode = ViewMode::Icons;
    view.sort = SortState{QStringLiteral("size"), SortDirection::Descending};
    view.columns = {ColumnState{QStringLiteral("name"), 320, true},
                    ColumnState{QStringLiteral("size"), 90, false}};
    view.scrollOffset = 1234;
    view.selectedNames = {QStringLiteral("a.txt"), QStringLiteral("Звіт.docx")};
    view.focusedName = QStringLiteral("a.txt");
    return view;
}

QByteArray compactJson(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

Workspace sampleWorkspace()
{
    Workspace workspace;
    workspace.name = QStringLiteral("Work");

    TabSet code;
    code.name = QStringLiteral("Code");
    code.tabs.push_back(Tab(FolderTarget{QStringLiteral("/home/user/src")}, sampleView()));
    code.tabs.push_back(Tab(SearchTarget{QStringLiteral("/home/user"), QStringLiteral("*.cpp")}));
    code.activeTabIndex = 1;

    TabSet photos;
    photos.name = QStringLiteral("Фото");
    photos.tabs.push_back(Tab(CollectionTarget{kCollectionId}));

    workspace.left.tabSets.push_back(std::move(code));
    workspace.left.tabSets.push_back(std::move(photos));
    workspace.left.activeTabSetIndex = 1;
    workspace.left.tree = TreeState{true, 240, {QStringLiteral("/home/user"), QStringLiteral("/tmp")},
                                    QStringLiteral("/home/user/src")};

    TabSet other;
    other.name = QStringLiteral("Other");
    other.tabs.push_back(Tab(UrlTarget{QUrl(QStringLiteral("https://example.com/a?b=c"))}));
    workspace.right.tabSets.push_back(std::move(other));
    return workspace;
}

} // namespace

class TestModel : public QObject
{
    Q_OBJECT

private slots:
    void targetKindsAndExternal_data()
    {
        QTest::addColumn<Target>("target");
        QTest::addColumn<int>("kind");
        QTest::addColumn<bool>("external");

        QTest::newRow("folder") << Target(FolderTarget{QStringLiteral("/a")}) << int(TargetKind::Folder) << false;
        QTest::newRow("search") << Target(SearchTarget{QStringLiteral("/a"), QStringLiteral("x")}) << int(TargetKind::Search) << false;
        QTest::newRow("collection") << Target(CollectionTarget{kCollectionId}) << int(TargetKind::Collection) << false;
        QTest::newRow("file") << Target(FileTarget{QStringLiteral("/a/b.txt")}) << int(TargetKind::File) << true;
        QTest::newRow("application") << Target(ApplicationTarget{QStringLiteral("/bin/app"), {}}) << int(TargetKind::Application) << true;
        QTest::newRow("url") << Target(UrlTarget{QUrl(QStringLiteral("https://example.com"))}) << int(TargetKind::Url) << true;
    }

    void targetKindsAndExternal()
    {
        QFETCH(Target, target);
        QFETCH(int, kind);
        QFETCH(bool, external);
        QCOMPARE(int(target.kind()), kind);
        QCOMPARE(target.isExternal(), external);
    }

    void tabRoundTripsForEveryKind_data()
    {
        QTest::addColumn<Target>("target");

        QTest::newRow("folder") << Target(FolderTarget{QStringLiteral("/home/user/Документи")});
        QTest::newRow("search") << Target(SearchTarget{QStringLiteral("C:/Users"), QStringLiteral("name:*.pdf size>1MB")});
        QTest::newRow("collection") << Target(CollectionTarget{kCollectionId});
        QTest::newRow("file") << Target(FileTarget{QStringLiteral("/home/user/notes.txt")});
        QTest::newRow("application") << Target(ApplicationTarget{
            QStringLiteral("C:/Program Files/App/app.exe"), {QStringLiteral("--open"), QStringLiteral("a b|c")}});
        QTest::newRow("url") << Target(UrlTarget{QUrl(QStringLiteral("https://example.com/Path/файл?q=1#top"))});
    }

    void tabRoundTripsForEveryKind()
    {
        QFETCH(Target, target);
        const Tab original(target, sampleView());

        const QByteArray text = compactJson(json::toJson(original));
        const QJsonObject parsed = QJsonDocument::fromJson(text).object();
        const auto restored = json::tabFromJson(parsed);

        QVERIFY(restored.has_value());
        QCOMPARE(restored->id(), original.id());
        QCOMPARE(int(restored->target().kind()), int(original.target().kind()));
        QVERIFY(TargetComparer::standard().equals(restored->target(), original.target()));
        QVERIFY(restored->view() == original.view());
        // Byte-equal JSON: no field was lost or changed on the way.
        QCOMPARE(compactJson(json::toJson(*restored)), text);
    }

    void jsonShapeHasKindAndTypedFields()
    {
        const QJsonObject search = json::toJson(Target(SearchTarget{QStringLiteral("/data"), QStringLiteral("report")}));
        QCOMPARE(search.value(QStringLiteral("kind")).toString(), QStringLiteral("search"));
        QCOMPARE(search.value(QStringLiteral("rootPath")).toString(), QStringLiteral("/data"));
        QCOMPARE(search.value(QStringLiteral("query")).toString(), QStringLiteral("report"));
        QCOMPARE(search.size(), 3);

        const QJsonObject app = json::toJson(Target(ApplicationTarget{QStringLiteral("/bin/app"), {QStringLiteral("-x")}}));
        QCOMPARE(app.value(QStringLiteral("kind")).toString(), QStringLiteral("application"));
        QVERIFY(app.value(QStringLiteral("arguments")).isArray());
        QCOMPARE(app.value(QStringLiteral("arguments")).toArray().first().toString(), QStringLiteral("-x"));

        const QJsonObject collection = json::toJson(Target(CollectionTarget{kCollectionId}));
        QCOMPARE(collection.value(QStringLiteral("id")).toString(), QStringLiteral("6f1c2a9e-7d1b-4c3e-9a51-2f0c8b7d4e11"));

        const QJsonObject tab = json::toJson(Tab(FolderTarget{QStringLiteral("/x")}));
        QVERIFY(tab.contains(QStringLiteral("id")));
        QVERIFY(tab.value(QStringLiteral("target")).isObject());
        QVERIFY(tab.value(QStringLiteral("view")).isObject());
        // Memory-only state is not written.
        QVERIFY(!tab.contains(QStringLiteral("availability")));
        QVERIFY(!tab.contains(QStringLiteral("history")));
    }

    void invalidJsonIsRejected()
    {
        QVERIFY(!json::targetFromJson(QJsonObject{}).has_value());
        QVERIFY(!json::targetFromJson(QJsonObject{{QStringLiteral("kind"), QStringLiteral("archive")}}).has_value());
        // A path with separators is never parsed into a kind: kind is required.
        QVERIFY(!json::targetFromJson(QJsonObject{{QStringLiteral("path"), QStringLiteral("archive|key")}}).has_value());
        QVERIFY(!json::targetFromJson(QJsonObject{{QStringLiteral("kind"), QStringLiteral("folder")}}).has_value());
        QVERIFY(!json::targetFromJson(QJsonObject{{QStringLiteral("kind"), QStringLiteral("collection")},
                                                  {QStringLiteral("id"), QStringLiteral("not-a-uuid")}}).has_value());
        QVERIFY(!json::tabFromJson(QJsonObject{}).has_value());
    }

    void workspaceRoundTrips()
    {
        const Workspace original = sampleWorkspace();
        const QByteArray text = compactJson(json::toJson(original));
        const auto restored = json::workspaceFromJson(QJsonDocument::fromJson(text).object());

        QVERIFY(restored.has_value());
        QCOMPARE(restored->id, original.id);
        QCOMPARE(restored->name, original.name);
        QCOMPARE(restored->left.tabSets.size(), std::size_t(2));
        QCOMPARE(restored->left.activeTabSetIndex, 1);
        QCOMPARE(restored->left.tabSets[0].name, QStringLiteral("Code"));
        QCOMPARE(restored->left.tabSets[0].activeTabIndex, 1);
        QCOMPARE(restored->left.tabSets[0].tabs.size(), std::size_t(2));
        QVERIFY(restored->left.tabSets[0].tabs[0].view() == sampleView());
        QCOMPARE(restored->left.tabSets[1].name, QStringLiteral("Фото"));
        QCOMPARE(int(restored->left.tabSets[1].tabs[0].target().kind()), int(TargetKind::Collection));
        QCOMPARE(restored->right.tabSets.size(), std::size_t(1));
        QVERIFY(restored->left.tree == original.left.tree);
        QVERIFY(restored->right.tree == TreeState{});
        QCOMPARE(compactJson(json::toJson(*restored)), text);
    }

    void unavailableTargetKeepsTabAndViewState()
    {
        Tab tab(FolderTarget{QStringLiteral("/mnt/usb/photos")}, sampleView());
        QVERIFY(tab.availability().isAvailable());
        QVERIFY(tab.availability().actions().isEmpty());

        tab.markUnavailable(UnavailableReason::DeviceNotReady);

        QVERIFY(!tab.availability().isAvailable());
        QCOMPARE(tab.availability().reason(), std::optional(UnavailableReason::DeviceNotReady));
        QCOMPARE(tab.availability().actions(),
                 (QList<RecoveryAction>{RecoveryAction::Retry, RecoveryAction::Find, RecoveryAction::Up}));
        QVERIFY(tab.view() == sampleView());
        QCOMPARE(tab.target().as<FolderTarget>()->path, QStringLiteral("/mnt/usb/photos"));

        tab.markAvailable();
        QVERIFY(tab.availability().isAvailable());
        QVERIFY(tab.view() == sampleView());
    }

    void navigationKeepsViewStateAndRejectsExternal()
    {
        Tab tab(FolderTarget{QStringLiteral("/a")}, sampleView());

        QCOMPARE(tab.navigate(FileTarget{QStringLiteral("/a/b.txt")}), NavigationResult::RejectedExternal);
        QCOMPARE(tab.navigate(ApplicationTarget{QStringLiteral("/bin/app"), {}}), NavigationResult::RejectedExternal);
        QCOMPARE(tab.navigate(UrlTarget{QUrl(QStringLiteral("https://example.com"))}), NavigationResult::RejectedExternal);
        QCOMPARE(tab.target().as<FolderTarget>()->path, QStringLiteral("/a"));
        QCOMPARE(tab.history().backCount(), 0);

        QCOMPARE(tab.navigate(FolderTarget{QStringLiteral("/a/")}), NavigationResult::SameTarget);

        tab.markUnavailable(UnavailableReason::NotFound);
        QCOMPARE(tab.navigate(SearchTarget{QStringLiteral("/a"), QStringLiteral("q")}), NavigationResult::Navigated);
        QCOMPARE(int(tab.target().kind()), int(TargetKind::Search));
        QVERIFY(tab.availability().isAvailable());
        QVERIFY(tab.view() == sampleView());

        QVERIFY(tab.goBack());
        QCOMPARE(int(tab.target().kind()), int(TargetKind::Folder));
        QVERIFY(tab.goForward());
        QCOMPARE(int(tab.target().kind()), int(TargetKind::Search));
    }
};

QTEST_GUILESS_MAIN(TestModel)
#include "tst_model.moc"
