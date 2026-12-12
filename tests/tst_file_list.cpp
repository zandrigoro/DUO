#include <QElapsedTimer>
#include <QFile>
#include <QPromise>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>

#include <algorithm>
#include <latch>
#include <limits>
#include <memory>
#include <thread>
#include <vector>

#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/file_list_columns.h"
#include "duo/core/list/file_list_model.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "test_support.h"

using namespace duo::core;

namespace {

const QDateTime kT1(QDate(2024, 1, 1), QTime(10, 0), QTimeZone::UTC);
const QDateTime kT2(QDate(2024, 6, 1), QTime(10, 0), QTimeZone::UTC);
const QDateTime kT3(QDate(2025, 1, 1), QTime(10, 0), QTimeZone::UTC);

FolderItem file(const QString &name, std::optional<qint64> size = 0, QDateTime modified = kT1,
                bool hidden = false)
{
    FolderItem item;
    item.name = name;
    item.size = size;
    item.lastModifiedUtc = modified;
    item.isHidden = hidden;
    return item;
}

FolderItem folder(const QString &name, QDateTime modified = kT1)
{
    FolderItem item;
    item.name = name;
    item.isFolder = true;
    item.lastModifiedUtc = modified;
    return item;
}

// A file with every file-system column set (created and accessed derived from `modified`).
FolderItem fullFile(const QString &name, qint64 size, QDateTime modified, ItemAttributes attributes)
{
    FolderItem item = file(name, size, modified);
    item.createdUtc = modified.addDays(-30);
    item.lastAccessUtc = modified.addDays(2);
    item.attributes = attributes;
    return item;
}

ItemAttributes windowsAttributes(quint16 bits)
{
    return {ItemAttributes::Kind::Windows, bits};
}

ItemAttributes unixAttributes(quint16 bits)
{
    return {ItemAttributes::Kind::Unix, bits};
}

QStringList visibleIds(const QList<ColumnState> &columns)
{
    QStringList ids;
    for (const ColumnState &column : columns) {
        if (column.visible)
            ids << column.id;
    }
    return ids;
}

QStringList allIds(const QList<ColumnState> &columns)
{
    QStringList ids;
    for (const ColumnState &column : columns)
        ids << column.id;
    return ids;
}

QStringList namesOf(const FileListModel &model)
{
    QStringList names;
    for (int row = 0; row < model.rowCount(); ++row)
        names << model.itemAt(row).name;
    return names;
}

QStringList sorted(const QList<FolderItem> &items, FileListColumn column, SortDirection direction,
                   const QLocale &locale = QLocale(QLocale::English))
{
    FileListModel model;
    model.setShowHidden(true);
    model.setSort(SortState{fileListColumnId(column), direction});
    model.setListing(prepareListing(items, locale));
    return namesOf(model);
}

bool writeFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly);
}

Workspace workspaceWith(const QString &leftPath, const QString &rightPath)
{
    const auto pane = [](const QString &path) {
        TabSet set;
        set.tabs.emplace_back(FolderTarget{path});
        PaneState state;
        state.tabSets.push_back(std::move(set));
        return state;
    };
    Workspace workspace;
    workspace.left = pane(leftPath);
    workspace.right = pane(rightPath);
    return workspace;
}

// A folder source whose read never ends on its own: the test sees whether it was canceled.
class PendingSource final : public FolderSource
{
public:
    PendingSource(Target target, std::vector<std::shared_ptr<QPromise<FolderReadResult>>> &log)
        : m_target(std::move(target)), m_log(log)
    {
    }
    const Target &target() const override { return m_target; }
    FolderCapabilities capabilities() const override { return {}; }
    QFuture<FolderReadResult> read() override
    {
        auto promise = std::make_shared<QPromise<FolderReadResult>>();
        promise->start();
        m_log.push_back(promise);
        return promise->future();
    }
    QFuture<FolderReadResult> refresh() override { return read(); }

private:
    Target m_target;
    std::vector<std::shared_ptr<QPromise<FolderReadResult>>> &m_log;
};

class PendingProvider final : public FolderSourceProvider
{
public:
    mutable std::vector<std::shared_ptr<QPromise<FolderReadResult>>> reads;

    bool canOpen(const Target &target) const override
    {
        return target.kind() == TargetKind::Folder;
    }
    std::unique_ptr<FolderSource> open(const Target &target) const override
    {
        return std::make_unique<PendingSource>(target, reads);
    }
};

} // namespace

class TestFileList : public QObject
{
    Q_OBJECT

private slots:
    void alignedHours()
    {
        FileListModel model;
        const QDateTime local(QDate(2026, 12, 12), QTime(9, 3));
        model.setListing(prepareListing({file(QStringLiteral("a"), 1, local.toUTC())}, QLocale()));
        const QModelIndex time = model.index(0, static_cast<int>(FileListColumn::Modified));
        model.setDisplayLocale(QLocale(QLocale::Ukrainian, QLocale::Ukraine));
        QVERIFY(time.data().toString().contains(QStringLiteral("09:03")));
        model.setDisplayLocale(QLocale(QLocale::English, QLocale::UnitedStates));
        QVERIFY(time.data().toString().contains(QStringLiteral("\u20079:03")));
    }

    // First in this program on purpose: the first collator use of the process is the one that
    // crashed. Two pane reads prepare their listings on pool threads at the same time; on
    // macOS the collator's one-time locale setup was not thread-safe (task 018-fix-1). Several
    // threads start together, each time on a locale not used before in this process.
    void listingsPreparedOnSeveralThreadsAtOnce()
    {
        QList<FolderItem> items;
        for (int i = 0; i < 200; ++i)
            items << file(QStringLiteral("name %1.txt").arg(199 - i));
        const QList<QLocale> locales = {
            QLocale(QLocale::German, QLocale::Germany),   QLocale(QLocale::French, QLocale::France),
            QLocale(QLocale::Swedish, QLocale::Sweden),   QLocale(QLocale::Polish, QLocale::Poland),
            QLocale(QLocale::Turkish, QLocale::Turkey),   QLocale(QLocale::Spanish, QLocale::Spain),
            QLocale(QLocale::Czech, QLocale::CzechRepublic), QLocale(QLocale::Japanese, QLocale::Japan)};
        constexpr int kThreads = 8;
        for (const QLocale &locale : locales) {
            std::latch start(kThreads);
            std::vector<std::vector<int>> ranks(kThreads);
            std::vector<std::thread> threads;
            for (int t = 0; t < kThreads; ++t) {
                threads.emplace_back([&, t] {
                    start.arrive_and_wait();
                    ranks[static_cast<std::size_t>(t)] = prepareListing(items, locale).nameRank;
                });
            }
            for (std::thread &thread : threads)
                thread.join();
            for (int t = 1; t < kThreads; ++t)
                QCOMPARE(ranks[static_cast<std::size_t>(t)], ranks[0]);
            // "name 2" before "name 10": the collator works (natural order).
            QVERIFY(ranks[0][197] < ranks[0][189]);
        }
    }

    void sortsByEachColumnInBothDirections()
    {
        const QList<FolderItem> items = {
            file(QStringLiteral("b.dat"), 10, kT3), file(QStringLiteral("a.txt"), 30, kT2),
            file(QStringLiteral("c"), 20, kT1),     folder(QStringLiteral("zdir"), kT1),
            folder(QStringLiteral("adir"), kT3),
        };
        const auto asc = SortDirection::Ascending;
        const auto desc = SortDirection::Descending;
        QCOMPARE(sorted(items, FileListColumn::Name, asc),
                 QStringList({"adir", "zdir", "a.txt", "b.dat", "c"}));
        QCOMPARE(sorted(items, FileListColumn::Name, desc),
                 QStringList({"zdir", "adir", "c", "b.dat", "a.txt"}));
        // Folders have no size: they keep name order.
        QCOMPARE(sorted(items, FileListColumn::Size, asc),
                 QStringList({"adir", "zdir", "b.dat", "c", "a.txt"}));
        QCOMPARE(sorted(items, FileListColumn::Size, desc),
                 QStringList({"adir", "zdir", "a.txt", "c", "b.dat"}));
        // "c" has no extension: an empty value, last in both directions.
        QCOMPARE(sorted(items, FileListColumn::Ext, asc),
                 QStringList({"adir", "zdir", "b.dat", "a.txt", "c"}));
        QCOMPARE(sorted(items, FileListColumn::Ext, desc),
                 QStringList({"adir", "zdir", "a.txt", "b.dat", "c"}));
        QCOMPARE(sorted(items, FileListColumn::Modified, asc),
                 QStringList({"zdir", "adir", "c", "a.txt", "b.dat"}));
        QCOMPARE(sorted(items, FileListColumn::Modified, desc),
                 QStringList({"adir", "zdir", "b.dat", "a.txt", "c"}));
    }

    void foldersAreFirstInBothDirections()
    {
        const QList<FolderItem> items = {file(QStringLiteral("a"), 1), folder(QStringLiteral("z")),
                                         file(QStringLiteral("0"), 2), folder(QStringLiteral("b"))};
        for (int c = 0; c < kFileListColumnCount; ++c) {
            for (const auto direction : {SortDirection::Ascending, SortDirection::Descending}) {
                const QStringList names =
                    sorted(items, static_cast<FileListColumn>(c), direction);
                QVERIFY2(names.indexOf("z") < 2 && names.indexOf("b") < 2,
                         qPrintable(names.join(',')));
            }
        }
    }

    void tiesAreBrokenByName()
    {
        const QList<FolderItem> items = {file(QStringLiteral("c.txt"), 5),
                                         file(QStringLiteral("a.txt"), 5),
                                         file(QStringLiteral("b.txt"), 5)};
        QCOMPARE(sorted(items, FileListColumn::Size, SortDirection::Descending),
                 QStringList({"a.txt", "b.txt", "c.txt"}));
    }

    void namesHaveNaturalNumberOrder()
    {
        const QList<FolderItem> items = {file(QStringLiteral("file10")),
                                         file(QStringLiteral("file2")),
                                         file(QStringLiteral("File1")),
                                         file(QStringLiteral("file1a"))};
        QCOMPARE(sorted(items, FileListColumn::Name, SortDirection::Ascending),
                 QStringList({"File1", "file1a", "file2", "file10"}));
    }

    void ukrainianNamesFollowTheUkrainianAlphabet()
    {
        const QList<FolderItem> items = {
            file(QStringLiteral("ї.txt")), file(QStringLiteral("є.txt")),
            file(QStringLiteral("и.txt")), file(QStringLiteral("і.txt")),
            file(QStringLiteral("ж.txt")), file(QStringLiteral("е.txt")),
            file(QStringLiteral("ґ.txt")), file(QStringLiteral("г.txt")),
            file(QStringLiteral("й.txt")),
        };
        QCOMPARE(sorted(items, FileListColumn::Name, SortDirection::Ascending,
                        QLocale(QLocale::Ukrainian, QLocale::Ukraine)),
                 QStringList({"г.txt", "ґ.txt", "е.txt", "є.txt", "ж.txt", "и.txt", "і.txt",
                              "ї.txt", "й.txt"}));
    }

    void composedAndDecomposedNamesSortTogether()
    {
        const QString composed = QStringLiteral("йа.txt"); // U+0439
        // и + U+0306 (combining breve) + б
        const QString decomposed = QString::fromUtf8("\xD0\xB8\xCC\x86\xD0\xB1.txt");
        QVERIFY(decomposed.normalized(QString::NormalizationForm_C).startsWith(QStringLiteral("й")));
        // Without normalization the decomposed name could sort with the "и" names.
        const QList<FolderItem> items = {file(QStringLiteral("иб.txt")), file(decomposed),
                                         file(QStringLiteral("ка.txt")), file(composed),
                                         file(QStringLiteral("ия.txt"))};
        const QStringList names = sorted(items, FileListColumn::Name, SortDirection::Ascending,
                                         QLocale(QLocale::Ukrainian, QLocale::Ukraine));
        QCOMPARE(names, QStringList({"иб.txt", "ия.txt", composed, decomposed, "ка.txt"}));
    }

    void sizesAreShownInCompactUnits()
    {
        const QLocale english(QLocale::English, QLocale::UnitedStates);
        FileListTexts texts;
        // Under 1 KB: the short unit like the other sizes ("812 B" / "812 Б"), no plural word.
        texts.smallSize = QStringLiteral("%1 B");
        QCOMPARE(formatFileSize(0, english, texts), QStringLiteral("0 B"));
        QCOMPARE(formatFileSize(812, english, texts), QStringLiteral("812 B"));
        QCOMPARE(formatFileSize(1023, english, texts), QStringLiteral("1023 B"));
        texts.smallSize = QStringLiteral("%1 Б");
        QCOMPARE(formatFileSize(812, english, texts), QStringLiteral("812 Б"));
        QCOMPARE(formatFileSize(1024, english, texts), QStringLiteral("1.0 kB"));
        QCOMPARE(formatFileSize(123456, english, texts), QStringLiteral("121 kB"));
        QCOMPARE(formatFileSize(4718592, english, texts), QStringLiteral("4.5 MB"));
        QCOMPARE(formatFileSize(Q_INT64_C(1500000000), english, texts), QStringLiteral("1.4 GB"));
        QCOMPARE(formatFileSize(Q_INT64_C(5000000000000), english, texts),
                 QStringLiteral("4.5 TB"));
        // The units and the decimal sign come from the locale.
        const QLocale ukrainian(QLocale::Ukrainian, QLocale::Ukraine);
        QCOMPARE(formatFileSize(4718592, ukrainian, texts),
                 ukrainian.formattedDataSize(4718592, 1, QLocale::DataSizeTraditionalFormat));
        QVERIFY(formatFileSize(4718592, ukrainian, texts).startsWith(QStringLiteral("4,5")));

        // Sorting stays by the exact byte count (both are "121 kB").
        const QList<FolderItem> items = {file(QStringLiteral("a"), 123457),
                                         file(QStringLiteral("b"), 123456),
                                         file(QStringLiteral("c"), 123458)};
        QCOMPARE(sorted(items, FileListColumn::Size, SortDirection::Ascending),
                 QStringList({"b", "a", "c"}));
    }

    // The parallel path (10,000 names or more) must give exactly the order of the
    // single-thread path, in every locale, including the C locale of a Linux shell.
    void largeAndSmallListsSortNamesTheSameWay_data()
    {
        QTest::addColumn<QLocale>("locale");
        QTest::newRow("system") << QLocale::system();
        QTest::newRow("C") << QLocale::c();
        QTest::newRow("English") << QLocale(QLocale::English, QLocale::UnitedStates);
        QTest::newRow("Ukrainian") << QLocale(QLocale::Ukrainian, QLocale::Ukraine);
    }

    void largeAndSmallListsSortNamesTheSameWay()
    {
        QFETCH(QLocale, locale);
        // и + U+0306 (combining breve), that is "й" decomposed
        const QString decomposedY = QString::fromUtf8("Ð¸Ì");
        const QStringList mixed = {
            "file10.txt", "file2.txt", "File1.txt", "file1a.txt", "file02.txt", "file 3.txt",
            "a.txt", "A.txt", "B.txt", "b.txt", "Zeta", "zeta", "100", "9", "v1.10", "v1.9",
            "ї.txt", "є.txt", "и.txt", "і.txt", "ж.txt", "е.txt", "ґ.txt", "г.txt", "Г.txt",
            QStringLiteral("йа.txt"), decomposedY + QStringLiteral("а.txt"),
            decomposedY + QStringLiteral("б.txt"), "иб.txt", "ия.txt", "Ярослав", "яблуко",
            "Ελλάδα", "über", "Uber", "_x", "-y", ".hidden", "~tmp",
        };
        QList<FolderItem> small;
        for (const QString &name : mixed)
            small.append(file(name));
        // The same names first (same item indexes), then enough names for the parallel path,
        // mixed into the same ranges so that the merge of the parts matters.
        QList<FolderItem> large = small;
        for (int i = 0; i < 12000; ++i) {
            const QString &base = mixed[i % mixed.size()];
            large.append(file(QStringLiteral("%1%2").arg(base).arg(i)));
        }
        const auto orderOfMixed = [&](const PreparedListing &listing) {
            QList<QPair<int, QString>> ranked;
            for (int i = 0; i < mixed.size(); ++i)
                ranked.append({listing.nameRank[static_cast<std::size_t>(i)], mixed[i]});
            std::sort(ranked.begin(), ranked.end());
            QStringList names;
            for (const auto &entry : ranked)
                names << entry.second;
            return names;
        };
        const QStringList smallOrder = orderOfMixed(prepareListing(small, locale));
        const PreparedListing largeListing = prepareListing(large, locale);
        QCOMPARE(orderOfMixed(largeListing), smallOrder);

        // The ranks of the large list are a permutation (all distinct).
        std::vector<int> ranks = largeListing.nameRank;
        std::sort(ranks.begin(), ranks.end());
        for (std::size_t i = 0; i < ranks.size(); ++i)
            QCOMPARE(ranks[i], static_cast<int>(i));

        // Natural number order in every locale, C included.
        const auto before = [&](const QString &a, const QString &b) {
            return smallOrder.indexOf(a) < smallOrder.indexOf(b);
        };
        QVERIFY(before("File1.txt", "file2.txt"));
        QVERIFY(before("file2.txt", "file10.txt"));
        QVERIFY(before("9", "100"));
        QVERIFY(before("v1.9", "v1.10"));
    }

    void emptyValuesAreLast()
    {
        FolderItem unknown = file(QStringLiteral("unknown"), std::nullopt, QDateTime());
        const QList<FolderItem> items = {unknown, file(QStringLiteral("x.txt"), 5, kT1),
                                         file(QStringLiteral("y.txt"), 7, kT2)};
        for (const auto column : {FileListColumn::Size, FileListColumn::Ext,
                                  FileListColumn::Modified}) {
            for (const auto direction : {SortDirection::Ascending, SortDirection::Descending})
                QCOMPARE(sorted(items, column, direction).last(), QStringLiteral("unknown"));
        }
    }

    void displayFollowsTheLocale()
    {
        FileListModel model;
        model.setDisplayLocale(QLocale(QLocale::German, QLocale::Germany));
        model.setTexts({{"N", "E", "S", "M"}, {}, QStringLiteral("Bytes: %1")});
        model.setListing(prepareListing({folder(QStringLiteral("dir")),
                                         file(QStringLiteral("big.tar.gz"), 1234567, kT2),
                                         file(QStringLiteral("README"), 0, kT2)},
                                        QLocale(QLocale::English)));
        const auto text = [&](int row, FileListColumn column) {
            return model.data(model.index(row, static_cast<int>(column))).toString();
        };
        const auto at = [&](int row, FileListColumn column) {
            return model.index(row, static_cast<int>(column));
        };
        QCOMPARE(text(0, FileListColumn::Size), QString());
        QCOMPARE(text(0, FileListColumn::Ext), QString());
        QCOMPARE(text(1, FileListColumn::Name), QStringLiteral("big.tar"));
        QCOMPARE(text(1, FileListColumn::Ext), QStringLiteral("gz"));
        QCOMPARE(text(1, FileListColumn::Size), QStringLiteral("1,2 MB"));
        QCOMPARE(model.data(at(1, FileListColumn::Size), Qt::ToolTipRole).toString(),
                 QStringLiteral("Bytes: 1.234.567"));
        QVERIFY(!model.data(at(0, FileListColumn::Size), Qt::ToolTipRole).isValid()); // folder
        QCOMPARE(text(2, FileListColumn::Name), QStringLiteral("README"));
        QCOMPARE(text(2, FileListColumn::Ext), QString());
        QCOMPARE(text(1, FileListColumn::Modified),
                 QLocale(QLocale::German, QLocale::Germany)
                     .toString(kT2.toLocalTime(), QLocale::ShortFormat));
        QCOMPARE(model.data(at(1, FileListColumn::Size), FileListModel::RawValueRole).toLongLong(),
                 1234567);
        QCOMPARE(model.data(at(1, FileListColumn::Modified), FileListModel::RawValueRole)
                     .toDateTime(),
                 kT2);
        QCOMPARE(model.headerData(static_cast<int>(FileListColumn::Ext), Qt::Horizontal).toString(),
                 QStringLiteral("E"));
    }

    // As in Total Commander: Name without the last extension, Ext as written in the name.
    void namesAreSplitIntoNameAndExtension_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("isFolder");
        QTest::addColumn<QString>("base");
        QTest::addColumn<QString>("ext");
        QTest::newRow("txt") << "report.txt" << false << "report" << "txt";
        QTest::newRow("case kept") << "Photo.JPG" << false << "Photo" << "JPG";
        QTest::newRow("last only") << "archive.tar.gz" << false << "archive.tar" << "gz";
        QTest::newRow("a.b.c") << "a.b.c" << false << "a.b" << "c";
        QTest::newRow("no dot") << "README" << false << "README" << "";
        QTest::newRow("leading dot") << ".gitignore" << false << ".gitignore" << "";
        QTest::newRow("leading dot env") << ".env" << false << ".env" << "";
        QTest::newRow("leading dot and more") << ".config.json" << false << ".config" << "json";
        QTest::newRow("trailing dot") << "file." << false << "file." << "";
        QTest::newRow("folder with dot") << "my.folder" << true << "my.folder" << "";
        QTest::newRow("folder a.b.c") << "a.b.c" << true << "a.b.c" << "";
        QTest::newRow("ukrainian") << "Звіт за їжу.docx" << false << "Звіт за їжу" << "docx";
        QTest::newRow("ukrainian ext") << "файл.розш" << false << "файл" << "розш";
        // и + U+0306 (combining breve): the decomposed "й" stays in the name as written.
        QTest::newRow("decomposed") << QString::fromUtf8("\xD0\xB8\xCC\x86.txt") << false
                                    << QString::fromUtf8("\xD0\xB8\xCC\x86") << "txt";
        QTest::newRow("decomposed ext") << QString::fromUtf8("a.\xD0\xB8\xCC\x86") << false
                                        << "a" << QString::fromUtf8("\xD0\xB8\xCC\x86");
    }

    void namesAreSplitIntoNameAndExtension()
    {
        QFETCH(QString, name);
        QFETCH(bool, isFolder);
        QFETCH(QString, base);
        QFETCH(QString, ext);
        const SplitName split = splitFileName(name, isFolder);
        QCOMPARE(split.base, base);
        QCOMPARE(split.ext, ext);

        // The model shows the same split; the full name stays available (icon view tiles).
        FileListModel model;
        model.setListing(prepareListing({isFolder ? folder(name) : file(name)},
                                        QLocale(QLocale::English)));
        const auto data = [&](FileListColumn column, int role) {
            return model.data(model.index(0, static_cast<int>(column)), role).toString();
        };
        QCOMPARE(data(FileListColumn::Name, Qt::DisplayRole), base);
        QCOMPARE(data(FileListColumn::Ext, Qt::DisplayRole), ext);
        QCOMPARE(data(FileListColumn::Name, FileListModel::RawValueRole), base);
        QCOMPARE(data(FileListColumn::Ext, FileListModel::RawValueRole), ext);
        QCOMPARE(data(FileListColumn::Name, FileListModel::FullNameRole), name);
    }

    void sortByExtGroupsExtensionsAndTiesByName()
    {
        const QList<FolderItem> items = {
            file(QStringLiteral("b.txt")),  file(QStringLiteral("z.JPG")),
            file(QStringLiteral("a.jpg")),  file(QStringLiteral("zz")),
            file(QStringLiteral("a.txt")),  file(QStringLiteral(".gitignore")),
            file(QStringLiteral("x.mp10")), file(QStringLiteral("x.mp9")),
            folder(QStringLiteral("d.txt")), folder(QStringLiteral("c.zip")),
        };
        // Folders first (no extension, by name); "JPG" and "jpg" are one group, ties by
        // name; numbers in natural order (mp9 before mp10); no extension last.
        QCOMPARE(sorted(items, FileListColumn::Ext, SortDirection::Ascending),
                 QStringList({"c.zip", "d.txt", "a.jpg", "z.JPG", "x.mp9", "x.mp10", "a.txt",
                              "b.txt", ".gitignore", "zz"}));
        // Descending: groups reversed, ties still by name ascending, no extension still last.
        QCOMPARE(sorted(items, FileListColumn::Ext, SortDirection::Descending),
                 QStringList({"c.zip", "d.txt", "a.txt", "b.txt", "x.mp10", "x.mp9", "a.jpg",
                              "z.JPG", ".gitignore", "zz"}));
    }

    void sortByExtFollowsTheUkrainianAlphabet()
    {
        const QList<FolderItem> items = {file(QStringLiteral("a.ї")), file(QStringLiteral("a.є")),
                                         file(QStringLiteral("a.и")), file(QStringLiteral("a.г")),
                                         file(QStringLiteral("a.ґ"))};
        QCOMPARE(sorted(items, FileListColumn::Ext, SortDirection::Ascending,
                        QLocale(QLocale::Ukrainian, QLocale::Ukraine)),
                 QStringList({"a.г", "a.ґ", "a.є", "a.и", "a.ї"}));
    }

    void composedAndDecomposedExtensionsAreOneGroup()
    {
        const QString composed = QStringLiteral("b.й");                     // U+0439
        const QString decomposed = QString::fromUtf8("a.\xD0\xB8\xCC\x86"); // и + U+0306
        const QList<FolderItem> items = {file(composed), file(QStringLiteral("c.к")),
                                         file(QStringLiteral("z.и")), file(decomposed)};
        QCOMPARE(sorted(items, FileListColumn::Ext, SortDirection::Ascending,
                        QLocale(QLocale::Ukrainian, QLocale::Ukraine)),
                 QStringList({"z.и", decomposed, composed, "c.к"}));
    }

    void sortByNameUsesTheShownNameAndTiesByExt()
    {
        const QList<FolderItem> items = {
            file(QStringLiteral("report.txt")), file(QStringLiteral("report.doc")),
            file(QStringLiteral("report")),     file(QStringLiteral("report-2.txt")),
            file(QStringLiteral("a.b.zip")),    file(QStringLiteral("a.b.c")),
        };
        // Shown names: "a.b", "a.b", "report", "report", "report", "report-2": every "report"
        // comes before "report-2". Ties by extension, none first.
        QCOMPARE(sorted(items, FileListColumn::Name, SortDirection::Ascending),
                 QStringList({"a.b.c", "a.b.zip", "report", "report.doc", "report.txt",
                              "report-2.txt"}));
        QCOMPARE(sorted(items, FileListColumn::Name, SortDirection::Descending),
                 QStringList({"report-2.txt", "report.txt", "report.doc", "report", "a.b.zip",
                              "a.b.c"}));
    }

    void hiddenFilterAndFocus()
    {
        FileListModel model;
        model.setListing(prepareListing({file(QStringLiteral("a")),
                                         file(QStringLiteral("b"), 0, kT1, true),
                                         file(QStringLiteral("c"))},
                                        QLocale(QLocale::English)));
        QCOMPARE(namesOf(model), QStringList({"a", "c"}));
        QCOMPARE(model.hiddenNotShownCount(), qsizetype(1));
        QCOMPARE(model.totalCount(), qsizetype(3));

        model.setFocusedRow(1); // "c"
        model.setShowHidden(true);
        QCOMPARE(namesOf(model), QStringList({"a", "b", "c"}));
        QCOMPARE(model.hiddenNotShownCount(), qsizetype(0));
        QCOMPARE(model.focusedRow(), 2); // still "c"

        model.setFocusedRow(1); // "b", hidden
        model.setShowHidden(false);
        QCOMPARE(model.focusedRow(), 0); // "b" is gone: the first row

        model.setFocusedRow(1);
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        model.setSort(SortState{QStringLiteral("name"), SortDirection::Descending});
        QCOMPARE(resets.size(), 1);
        QCOMPARE(namesOf(model), QStringList({"c", "a"}));
        QCOMPARE(model.focusedRow(), 0); // "c" followed the sort
        model.setSort(SortState{QStringLiteral("name"), SortDirection::Descending});
        QCOMPARE(resets.size(), 1); // no-op
    }

    void showHiddenUpdatesBothPanes()
    {
        QTemporaryDir left;
        QTemporaryDir right;
        for (const QTemporaryDir *dir : {&left, &right}) {
            QVERIFY(writeFile(dir->filePath(QStringLiteral("visible.txt"))));
            QVERIFY(writeFile(dir->filePath(QStringLiteral(".hidden"))));
            if (duo::tests::isWindows())
                QVERIFY(duo::tests::runWindowsCommand(
                    {QStringLiteral("attrib"), QStringLiteral("+h"),
                     QDir::toNativeSeparators(dir->filePath(QStringLiteral(".hidden")))}));
        }
        WindowLayoutState state(workspaceWith(left.path(), right.path()));
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList leftList(state, PaneSide::Left, settings, registry);
        PaneList rightList(state, PaneSide::Right, settings, registry);
        QTRY_COMPARE(leftList.status(), PaneList::Status::Ready);
        QTRY_COMPARE(rightList.status(), PaneList::Status::Ready);
        QCOMPARE(leftList.model()->rowCount(), 1);
        QCOMPARE(rightList.model()->rowCount(), 1);
        QCOMPARE(leftList.model()->hiddenNotShownCount(), qsizetype(1));

        QSignalSpy leftStatus(&leftList, &PaneList::statusChanged);
        settings.setShowHidden(true);
        QCOMPARE(leftList.model()->rowCount(), 2);
        QCOMPARE(rightList.model()->rowCount(), 2);
        QCOMPARE(leftStatus.size(), 1);
        settings.setShowHidden(true); // no-op
        QCOMPARE(leftStatus.size(), 1);
        settings.setShowHidden(false);
        QCOMPARE(leftList.model()->rowCount(), 1);
        QCOMPARE(rightList.model()->rowCount(), 1);
    }

    void unavailableFolderShowsTheReason()
    {
        QTemporaryDir dir;
        const QString missing = dir.filePath(QStringLiteral("does-not-exist"));
        // A move in the same tab to a missing folder shows the reason. (A tab shown with a
        // missing folder, as at start, goes to the parent instead: tst_state.)
        WindowLayoutState state(workspaceWith(dir.path(), dir.path()));
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        state.navigateActiveTab(PaneSide::Left, FolderTarget{missing});
        QTRY_COMPARE(list.status(), PaneList::Status::Unavailable);
        QVERIFY(list.unavailableReason() == UnavailableReason::NotFound);
        QCOMPARE(list.model()->rowCount(), 0);
        QCOMPARE(list.folderPath(), missing);
    }

    void readIsCanceledWhenTheFolderChangesOrThePaneCloses()
    {
        FolderSourceRegistry registry;
        auto provider = std::make_unique<PendingProvider>();
        PendingProvider *pending = provider.get();
        registry.add(std::move(provider));

        WindowLayoutState state(workspaceWith(QStringLiteral("/one"), QStringLiteral("/two")));
        ListSettings settings;
        auto list = std::make_unique<PaneList>(state, PaneSide::Left, settings, registry);
        QCOMPARE(list->status(), PaneList::Status::Reading);
        QCOMPARE(pending->reads.size(), std::size_t(1));
        QVERIFY(!pending->reads[0]->isCanceled());

        state.swapPanes(); // the left pane now shows another tab and folder
        QCOMPARE(pending->reads.size(), std::size_t(2));
        QVERIFY(pending->reads[0]->isCanceled());
        QVERIFY(!pending->reads[1]->isCanceled());
        QCOMPARE(list->folderPath(), QStringLiteral("/two"));

        state.setActivePane(PaneSide::Right); // no folder change: no new read
        QCOMPARE(pending->reads.size(), std::size_t(2));

        list.reset(); // pane closed
        QVERIFY(pending->reads[1]->isCanceled());
    }

    void readProgressIsReported()
    {
        QTemporaryDir dir;
        for (int i = 0; i < 3000; ++i)
            QVERIFY(writeFile(dir.filePath(QStringLiteral("f%1").arg(i))));
        WindowLayoutState state(workspaceWith(dir.path(), dir.path()));
        ListSettings settings;
        const auto registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        QTRY_COMPARE(list.status(), PaneList::Status::Ready);
        QCOMPARE(list.readProgress(), qsizetype(3000));
        QCOMPARE(list.model()->rowCount(), 3000);
    }

    void sortAndWidthGoIntoTheViewStateOnce()
    {
        FolderSourceRegistry registry; // nothing is read
        WindowLayoutState state(workspaceWith(QStringLiteral("/one"), QStringLiteral("/two")));
        ListSettings settings;
        PaneList list(state, PaneSide::Left, settings, registry);
        QSignalSpy tabViews(&state, &WindowLayoutState::tabViewChanged);
        QSignalSpy layout(&state, &WindowLayoutState::changed);
        QSignalSpy views(&list, &PaneList::viewChanged);

        list.sortBy(FileListColumn::Size);
        QCOMPARE(tabViews.size(), 1);
        QCOMPARE(views.size(), 1);
        const SortState sizeAscending{QStringLiteral("size"), SortDirection::Ascending};
        QCOMPARE(state.activeTab(PaneSide::Left)->view().sort, sizeAscending);
        QCOMPARE(list.model()->sortState().column, QStringLiteral("size"));

        list.sortBy(FileListColumn::Size); // second click reverses
        QCOMPARE(tabViews.size(), 2);
        QCOMPARE(state.activeTab(PaneSide::Left)->view().sort.direction,
                 SortDirection::Descending);
        QCOMPARE(list.model()->sortState().direction, SortDirection::Descending);

        list.setColumnWidth(FileListColumn::Name, 240);
        QCOMPARE(tabViews.size(), 3);
        QCOMPARE(list.columnWidth(FileListColumn::Name), 240);
        list.setColumnWidth(FileListColumn::Name, 240); // no-op
        QCOMPARE(tabViews.size(), 3);
        list.setColumnWidth(FileListColumn::Name, 250);
        QCOMPARE(tabViews.size(), 4);
        QCOMPARE(layout.size(), 0); // the window layout is not touched

        // The right pane's tab is untouched.
        QCOMPARE(state.activeTab(PaneSide::Right)->view(), ViewState{});
    }

    // The view mode button: one click switches table <-> icons; sort and rows stay the same.
    void viewModeGoesIntoTheViewStateOnce()
    {
        FolderSourceRegistry registry; // nothing is read
        WindowLayoutState state(workspaceWith(QStringLiteral("/one"), QStringLiteral("/two")));
        ListSettings settings;
        PaneList left(state, PaneSide::Left, settings, registry);
        PaneList right(state, PaneSide::Right, settings, registry);
        left.sortBy(FileListColumn::Size);
        QSignalSpy leftViews(&left, &PaneList::viewChanged);
        QSignalSpy rightViews(&right, &PaneList::viewChanged);

        QCOMPARE(left.viewMode(), ViewMode::Table);
        left.toggleViewMode();
        QCOMPARE(left.viewMode(), ViewMode::Icons);
        QCOMPARE(state.activeTab(PaneSide::Left)->view().mode, ViewMode::Icons);
        QCOMPARE(leftViews.size(), 1);
        QCOMPARE(rightViews.size(), 0); // the other pane does not change
        QCOMPARE(right.viewMode(), ViewMode::Table);
        QCOMPARE(left.model()->sortState().column, QStringLiteral("size")); // sort kept

        left.toggleViewMode();
        QCOMPARE(left.viewMode(), ViewMode::Table);
        QCOMPARE(leftViews.size(), 2);

        // Swapping the panes: each list shows the mode of the tab it now has.
        left.toggleViewMode();
        state.swapPanes();
        QCOMPARE(left.viewMode(), ViewMode::Table);
        QCOMPARE(right.viewMode(), ViewMode::Icons);
    }

    // Created, Accessed, Attributes: unknown values are last in both directions.
    void newColumnsEmptyValuesAreLast()
    {
        FolderItem unknown = file(QStringLiteral("unknown"), 1, kT1);
        const QList<FolderItem> items = {
            unknown, fullFile(QStringLiteral("x.txt"), 5, kT1, unixAttributes(0644)),
            fullFile(QStringLiteral("y.txt"), 7, kT2, unixAttributes(0755))};
        for (const auto column : {FileListColumn::Created, FileListColumn::Accessed,
                                  FileListColumn::Attributes}) {
            for (const auto direction : {SortDirection::Ascending, SortDirection::Descending})
                QCOMPARE(sorted(items, column, direction).last(), QStringLiteral("unknown"));
        }
        QCOMPARE(sorted(items, FileListColumn::Created, SortDirection::Ascending),
                 (QStringList{"x.txt", "y.txt", "unknown"}));
        QCOMPARE(sorted(items, FileListColumn::Accessed, SortDirection::Descending),
                 (QStringList{"y.txt", "x.txt", "unknown"}));
    }

    void createdAndAccessedAreShownLikeModified()
    {
        FileListModel model;
        model.setDisplayLocale(QLocale(QLocale::German, QLocale::Germany));
        model.setListing(prepareListing({fullFile(QStringLiteral("a.txt"), 1, kT2, {})},
                                        QLocale(QLocale::English)));
        const QLocale german(QLocale::German, QLocale::Germany);
        const auto text = [&](FileListColumn column) {
            return model.data(model.index(0, static_cast<int>(column))).toString();
        };
        QCOMPARE(text(FileListColumn::Created),
                 german.toString(kT2.addDays(-30).toLocalTime(), QLocale::ShortFormat));
        QCOMPARE(text(FileListColumn::Accessed),
                 german.toString(kT2.addDays(2).toLocalTime(), QLocale::ShortFormat));
        QCOMPARE(model.data(model.index(0, static_cast<int>(FileListColumn::Created)),
                            FileListModel::RawValueRole)
                     .toDateTime(),
                 kT2.addDays(-30));
        QCOMPARE(text(FileListColumn::Attributes), QString()); // unknown
    }

    // Fake data of each OS family; the text does not depend on the OS the test runs on.
    void attributesText_data()
    {
        QTest::addColumn<int>("kind");
        QTest::addColumn<int>("bits");
        QTest::addColumn<QString>("text");
        const int windows = int(ItemAttributes::Kind::Windows);
        const int unix = int(ItemAttributes::Kind::Unix);
        QTest::newRow("windows none") << windows << 0 << "----";
        QTest::newRow("windows hidden archive")
            << windows << int(ItemAttributes::Hidden | ItemAttributes::Archive) << "-H-A";
        QTest::newRow("windows read-only")
            << windows << int(ItemAttributes::ReadOnly) << "R---";
        QTest::newRow("windows all")
            << windows
            << int(ItemAttributes::ReadOnly | ItemAttributes::Hidden | ItemAttributes::System
                   | ItemAttributes::Archive)
            << "RHSA";
        QTest::newRow("unix 755") << unix << 0755 << "rwxr-xr-x";
        QTest::newRow("unix 640") << unix << 0640 << "rw-r-----";
        QTest::newRow("unix 0") << unix << 0 << "---------";
        QTest::newRow("unix 777") << unix << 0777 << "rwxrwxrwx";
        QTest::newRow("unknown") << int(ItemAttributes::Kind::Unknown) << 0 << "";
    }

    void attributesText()
    {
        QFETCH(int, kind);
        QFETCH(int, bits);
        QFETCH(QString, text);
        QCOMPARE(formatAttributes({static_cast<ItemAttributes::Kind>(kind),
                                   static_cast<quint16>(bits)}),
                 text);
    }

    // Sorting by Attributes is sorting by the shown text.
    void attributesSortByTheShownText()
    {
        for (const auto kind : {ItemAttributes::Kind::Windows, ItemAttributes::Kind::Unix}) {
            const int count = kind == ItemAttributes::Kind::Windows ? 16 : 512;
            QList<FolderItem> items;
            QStringList texts;
            for (int bits = 0; bits < count; ++bits) {
                // Shuffled order in, names that do not follow the bits.
                const int value = (bits * 7 + 3) % count;
                const ItemAttributes attributes{kind, static_cast<quint16>(value)};
                items.append(fullFile(QStringLiteral("f%1").arg(bits), 1, kT1, attributes));
                texts << formatAttributes(attributes);
            }
            std::sort(texts.begin(), texts.end()); // code-point order
            const auto shown = [&](SortDirection direction) {
                FileListModel model;
                model.setShowHidden(true);
                model.setSort(SortState{fileListColumnId(FileListColumn::Attributes), direction});
                model.setListing(prepareListing(items, QLocale(QLocale::English)));
                QStringList result;
                for (int row = 0; row < model.rowCount(); ++row) {
                    result << model.data(model.index(row, int(FileListColumn::Attributes)))
                                  .toString();
                }
                return result;
            };
            QCOMPARE(shown(SortDirection::Ascending), texts);
            std::reverse(texts.begin(), texts.end());
            QCOMPARE(shown(SortDirection::Descending), texts);
        }
    }

    void defaultColumnsAndCompleteLayout()
    {
        const QList<ColumnState> defaults = completeFileListColumns({});
        // Folder (search results, task 035) is always second and not shown in a stored layout.
        QCOMPARE(allIds(defaults), (QStringList{"name", "folder", "ext", "size", "modified", "created",
                                                "accessed", "attributes"}));
        QCOMPARE(visibleIds(defaults), (QStringList{"name", "ext", "size", "modified"}));

        // Stored order kept, Name forced first and shown, Folder second and hidden (its width
        // kept), unknown and repeated ids dropped, missing columns added at the end.
        const QList<ColumnState> stored = {{"size", 80, true},       {"bogus", 10, true},
                                           {"name", 200, false},     {"attributes", 0, true},
                                           {"size", 99, false},      {"folder", 120, true}};
        const QList<ColumnState> complete = completeFileListColumns(stored);
        QCOMPARE(allIds(complete), (QStringList{"name", "folder", "size", "attributes", "ext", "modified",
                                                "created", "accessed"}));
        QCOMPARE(complete[0], (ColumnState{"name", 200, true}));
        QCOMPARE(complete[1], (ColumnState{"folder", 120, false}));
        QCOMPARE(complete[2], (ColumnState{"size", 80, true}));
        QCOMPARE(completeFileListColumns(complete), complete); // stable
    }

    // Show, hide, move and width: one notification per real change, none for a no-op.
    void columnChangesGoIntoTheViewStateOnce()
    {
        FolderSourceRegistry registry; // nothing is read
        WindowLayoutState state(workspaceWith(QStringLiteral("/one"), QStringLiteral("/two")));
        ListSettings settings;
        PaneList list(state, PaneSide::Left, settings, registry);
        QSignalSpy tabViews(&state, &WindowLayoutState::tabViewChanged);
        QSignalSpy views(&list, &PaneList::viewChanged);

        list.setColumnVisible(FileListColumn::Created, true);
        QCOMPARE(views.size(), 1);
        QCOMPARE(tabViews.size(), 1);
        QVERIFY(list.isColumnVisible(FileListColumn::Created));
        QCOMPARE(visibleIds(state.activeTab(PaneSide::Left)->view().columns),
                 (QStringList{"name", "ext", "size", "modified", "created"}));
        list.setColumnVisible(FileListColumn::Created, true); // no-op
        QCOMPARE(views.size(), 1);
        list.setColumnVisible(FileListColumn::Size, true); // already shown by default: no-op
        QCOMPARE(views.size(), 1);

        list.moveColumn(FileListColumn::Created, 2);
        QCOMPARE(views.size(), 2);
        QCOMPARE(allIds(list.columns()).mid(0, 4), (QStringList{"name", "folder", "created", "ext"}));
        list.moveColumn(FileListColumn::Created, 1); // before Folder: the same place, no-op
        QCOMPARE(views.size(), 2);

        list.setColumnWidth(FileListColumn::Created, 150);
        QCOMPARE(views.size(), 3);
        QCOMPARE(list.columnWidth(FileListColumn::Created), 150);
        list.setColumnWidth(FileListColumn::Created, 150); // no-op
        QCOMPARE(views.size(), 3);

        list.setColumnVisible(FileListColumn::Created, false);
        QCOMPARE(views.size(), 4);
        QVERIFY(!list.isColumnVisible(FileListColumn::Created));
        QCOMPARE(list.columnWidth(FileListColumn::Created), 150); // kept while hidden
        QCOMPARE(tabViews.size(), 4);

        // The other pane is untouched.
        QCOMPARE(state.activeTab(PaneSide::Right)->view(), ViewState{});
    }

    void nameIsAlwaysShownAndFirst()
    {
        FolderSourceRegistry registry;
        WindowLayoutState state(workspaceWith(QStringLiteral("/one"), QStringLiteral("/two")));
        ListSettings settings;
        PaneList list(state, PaneSide::Left, settings, registry);
        QSignalSpy views(&list, &PaneList::viewChanged);

        list.setColumnVisible(FileListColumn::Name, false);
        list.moveColumn(FileListColumn::Name, 3);
        QCOMPARE(views.size(), 0);
        QVERIFY(list.isColumnVisible(FileListColumn::Name));

        // Another column moved before Name lands right after it (after Folder, which stays second).
        list.moveColumn(FileListColumn::Modified, 0);
        QCOMPARE(views.size(), 1);
        QCOMPARE(allIds(list.columns()).mid(0, 3), (QStringList{"name", "folder", "modified"}));
        list.moveColumn(FileListColumn::Folder, 5); // Folder does not move
        list.setColumnVisible(FileListColumn::Folder, true); // and is shown with search results only
        QCOMPARE(views.size(), 1);
        list.moveColumn(FileListColumn::Modified, -5); // the same place: no-op
        QCOMPARE(views.size(), 1);
        list.moveColumn(FileListColumn::Modified, 100); // past the end: last
        QCOMPARE(allIds(list.columns()).last(), QStringLiteral("modified"));

        // Every column but Name can be hidden, the last one too.
        for (int c = 1; c < kFileListColumnCount; ++c)
            list.setColumnVisible(static_cast<FileListColumn>(c), false);
        QCOMPARE(visibleIds(list.columns()), QStringList{"name"});
        QCOMPARE(allIds(list.columns()).first(), QStringLiteral("name"));
    }

    void minimumWidthIsEnforced()
    {
        FolderSourceRegistry registry;
        WindowLayoutState state(workspaceWith(QStringLiteral("/one"), QStringLiteral("/two")));
        ListSettings settings;
        PaneList list(state, PaneSide::Left, settings, registry);
        list.setColumnMinimumWidth(FileListColumn::Size, 64);
        QCOMPARE(list.columnMinimumWidth(FileListColumn::Size), 64);
        QCOMPARE(list.columnMinimumWidth(FileListColumn::Ext), 0);

        QSignalSpy views(&list, &PaneList::viewChanged);
        list.setColumnWidth(FileListColumn::Size, 10);
        QCOMPARE(list.columnWidth(FileListColumn::Size), 64);
        QCOMPARE(views.size(), 1);
        list.setColumnWidth(FileListColumn::Size, 30); // still the minimum: no-op
        QCOMPARE(views.size(), 1);
        list.setColumnWidth(FileListColumn::Size, 90);
        QCOMPARE(list.columnWidth(FileListColumn::Size), 90);
        QCOMPARE(views.size(), 2);
    }

    // The 101,000-row preparation with every column filled is within 20 % of the same
    // listing with only the columns of task 008 filled (the new values are plain data).
    void prepareWithAllColumnsIsAsFast()
    {
        QList<FolderItem> basic;
        QList<FolderItem> full;
        basic.reserve(101000);
        full.reserve(101000);
        for (int i = 0; i < 1000; ++i) {
            basic.append(folder(QStringLiteral("folder%1").arg(i)));
            FolderItem withAll = basic.last();
            withAll.createdUtc = kT1;
            withAll.lastAccessUtc = kT2;
            withAll.attributes = unixAttributes(0755);
            full.append(withAll);
        }
        for (int i = 0; i < 100000; ++i) {
            const QDateTime modified = kT1.addSecs(i * 37 % 86400);
            basic.append(file(QStringLiteral("file%1.txt").arg(i), (i * 7919) % 100003, modified));
            full.append(fullFile(QStringLiteral("file%1.txt").arg(i), (i * 7919) % 100003,
                                 modified, windowsAttributes(quint16(i % 16))));
        }
        // Best of three each, alternating, so that one slow moment does not decide.
        qint64 basicMs = std::numeric_limits<qint64>::max();
        qint64 fullMs = std::numeric_limits<qint64>::max();
        QElapsedTimer timer;
        for (int round = 0; round < 3; ++round) {
            timer.start();
            PreparedListing a = prepareListing(basic, QLocale::system());
            basicMs = qMin(basicMs, timer.elapsed());
            timer.start();
            PreparedListing b = prepareListing(full, QLocale::system());
            fullMs = qMin(fullMs, timer.elapsed());
        }
        FileListModel model;
        model.setListing(prepareListing(full, QLocale::system()));
        qint64 worstSort = 0;
        for (const auto column : {FileListColumn::Created, FileListColumn::Accessed,
                                  FileListColumn::Attributes}) {
            for (const auto direction : {SortDirection::Descending, SortDirection::Ascending}) {
                timer.restart();
                model.setSort(SortState{fileListColumnId(column), direction});
                worstSort = qMax(worstSort, timer.elapsed());
            }
        }
        qInfo("prepare 101,000 rows: columns of 008 %lld ms, all columns %lld ms; longest sort "
              "by a new column %lld ms",
              basicMs, fullMs, worstSort);
        // 20 %, plus 5 ms for the timer's resolution on fast machines.
        QVERIFY2(fullMs <= basicMs * 12 / 10 + 5,
                 qPrintable(QStringLiteral("%1 vs %2").arg(fullMs).arg(basicMs)));
        QVERIFY2(worstSort < 200, qPrintable(QString::number(worstSort)));
    }

    void sortOf100000RowsIsFast()
    {
        QList<FolderItem> items;
        items.reserve(101000);
        for (int i = 0; i < 1000; ++i)
            items.append(folder(QStringLiteral("folder%1").arg(i)));
        for (int i = 0; i < 100000; ++i)
            items.append(file(QStringLiteral("file%1.txt").arg(i), (i * 7919) % 100003,
                              kT1.addSecs(i * 37 % 86400)));
        QElapsedTimer timer;
        timer.start();
        qInfo("system locale: %s", qPrintable(QLocale::system().name()));
        PreparedListing listing = prepareListing(items, QLocale::system());
        const qint64 prepareMs = timer.restart();
        FileListModel model;
        model.setListing(std::move(listing));
        qint64 worst = timer.elapsed();
        for (const auto *column : {"size", "modified", "ext", "name"}) {
            for (const auto direction : {SortDirection::Descending, SortDirection::Ascending}) {
                timer.restart();
                model.setSort(SortState{QString::fromLatin1(column), direction});
                worst = qMax(worst, timer.elapsed());
            }
        }
        qInfo("prepare (worker thread) %lld ms; longest sort of 101,000 rows %lld ms", prepareMs,
              worst);
        QCOMPARE(model.itemAt(1000).name, QStringLiteral("file0.txt"));
        QCOMPARE(model.itemAt(1002).name, QStringLiteral("file2.txt"));
        // Generous limit for slow CI machines; the probe measures the real app.
        QVERIFY2(worst < 200, qPrintable(QString::number(worst)));
    }
};

QTEST_GUILESS_MAIN(TestFileList)
#include "tst_file_list.moc"
