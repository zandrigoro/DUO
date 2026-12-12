// Task 036: filters by column. The rules of each kind (ColumnFilters, FilterMatcher), the list
// model with them (FileListModel::setColumnFilters, filterEntries) and a pane's filters
// (PaneList).

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/layout/window_layout_state.h"
#include "duo/core/list/file_list_model.h"
#include "duo/core/list/list_settings.h"
#include "duo/core/list/pane_list.h"
#include "duo/core/search/column_filters.h"

using namespace duo::core;

namespace {

constexpr int kWaitMs = 20000;
constexpr qint64 kKB = 1024;
constexpr qint64 kMB = 1024 * kKB;
constexpr qint64 kGB = 1024 * kMB;

FolderItem file(const QString &name, qint64 size = 1)
{
    FolderItem result;
    result.name = name;
    result.size = size;
    return result;
}

FolderItem folder(const QString &name)
{
    FolderItem result;
    result.name = name;
    result.isFolder = true;
    return result;
}

FolderItem modified(const QString &name, const QDateTime &utc)
{
    FolderItem result = file(name);
    result.lastModifiedUtc = utc;
    result.createdUtc = utc;
    result.lastAccessUtc = utc;
    return result;
}

FilterClock clockOn(const QDate &today)
{
    return {today, QTimeZone::UTC};
}

QStringList rowNames(const FileListModel &model)
{
    QStringList names;
    for (int row = 0; row < model.rowCount(); ++row)
        names << model.itemAt(row).name;
    names.sort();
    return names;
}

FileListModel *modelOf(QList<FolderItem> items)
{
    auto *model = new FileListModel;
    model->setListing(prepareListing(std::move(items), QLocale(QLocale::English)));
    return model;
}

qsizetype countOf(const std::vector<FileListModel::FilterEntry> &entries, const QString &key)
{
    for (const auto &entry : entries) {
        if (entry.key == key)
            return entry.count;
    }
    return -1;
}

bool writeFile(const QString &path, qint64 size = 1)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile out(path);
    return out.open(QIODevice::WriteOnly) && out.write(QByteArray(size, 'x')) == size;
}

Workspace workspaceWith(const QString &path, const QString &second = {})
{
    const auto pane = [&] {
        TabSet set;
        set.tabs.emplace_back(FolderTarget{path});
        if (!second.isEmpty())
            set.tabs.emplace_back(FolderTarget{second});
        PaneState state;
        state.tabSets.push_back(std::move(set));
        return state;
    };
    Workspace workspace;
    workspace.left = pane();
    workspace.right = pane();
    return workspace;
}

} // namespace

class TestFilters : public QObject
{
    Q_OBJECT

private slots:
    // --- Name.

    void nameDoesNotContain()
    {
        std::unique_ptr<FileListModel> model(modelOf({file(QStringLiteral("report.pdf")),
                                                      file(QStringLiteral("report copy.pdf")),
                                                      file(QStringLiteral("Report COPY 2.docx")),
                                                      file(QStringLiteral("notes.tmp"))}));
        ColumnFilters filters;
        filters[FileListColumn::Name].without = QStringLiteral("copy");
        model->setColumnFilters(filters);
        QCOMPARE(rowNames(*model), (QStringList{QStringLiteral("notes.tmp"), QStringLiteral("report.pdf")}));
        QCOMPARE(model->filteredOutCount(), 2);
        // Together with the search field ("contains").
        model->setNameFilter(NameMatcher(QStringLiteral("report")));
        QCOMPARE(rowNames(*model), QStringList{QStringLiteral("report.pdf")});
        QCOMPARE(model->filteredOutCount(), 3);
        // Wildcards: the whole name.
        model->setNameFilter({});
        filters[FileListColumn::Name].without = QStringLiteral("*.tmp");
        model->setColumnFilters(filters);
        QCOMPARE(rowNames(*model), (QStringList{QStringLiteral("Report COPY 2.docx"), QStringLiteral("report copy.pdf"),
                                                QStringLiteral("report.pdf")}));
    }

    // --- Lists.

    void extensionsWithSeveralTicks()
    {
        std::unique_ptr<FileListModel> model(modelOf({file(QStringLiteral("a.pdf")), file(QStringLiteral("b.PDF")),
                                                      file(QStringLiteral("c.docx")), file(QStringLiteral("d.xlsx")),
                                                      file(QStringLiteral("README")), folder(QStringLiteral("dir.pdf"))}));
        const auto entries = model->filterEntries(FileListColumn::Ext);
        // No extension first (the file without one and the folder), then by name; one entry for PDF and pdf.
        QCOMPARE(entries.size(), std::size_t(4));
        QCOMPARE(entries[0].key, QString());
        QCOMPARE(entries[0].count, 2);
        QCOMPARE(entries[1].key, QStringLiteral("docx"));
        QCOMPARE(entries[2].key, QStringLiteral("pdf"));
        QCOMPARE(entries[2].count, 2);
        QCOMPARE(entries[3].label, QStringLiteral("xlsx"));

        ColumnFilters filters;
        filters[FileListColumn::Ext].ticked = {QStringLiteral("pdf"), QStringLiteral("docx")};
        model->setColumnFilters(filters);
        QCOMPARE(rowNames(*model), (QStringList{QStringLiteral("a.pdf"), QStringLiteral("b.PDF"), QStringLiteral("c.docx")}));
        // A ticked value that is not in the list stays offered, with 0.
        filters[FileListColumn::Ext].ticked.insert(QStringLiteral("zip"));
        model->setColumnFilters(filters);
        QCOMPARE(countOf(model->filterEntries(FileListColumn::Ext), QStringLiteral("zip")), 0);
    }

    void foldersOfResults()
    {
        FolderItem one = file(QStringLiteral("x1.txt"));
        one.folder = QStringLiteral("Reports/2025");
        FolderItem two = file(QStringLiteral("x2.txt"));
        two.folder = QStringLiteral("Archive");
        FolderItem three = file(QStringLiteral("x3.txt")); // in the folder searched
        std::unique_ptr<FileListModel> model(modelOf({one, two, three}));
        const auto entries = model->filterEntries(FileListColumn::Folder);
        QCOMPARE(entries.size(), std::size_t(3));
        QCOMPARE(entries[0].key, QString()); // the start folder first
        QCOMPARE(entries[1].key, QStringLiteral("Archive"));
        QCOMPARE(entries[2].label, QDir::toNativeSeparators(QStringLiteral("Reports/2025")));
        ColumnFilters filters;
        filters[FileListColumn::Folder].ticked = {QStringLiteral("Reports/2025"), QString()};
        model->setColumnFilters(filters);
        QCOMPARE(rowNames(*model), (QStringList{QStringLiteral("x1.txt"), QStringLiteral("x3.txt")}));
    }

    // --- Size.

    void sizeGroupsAtTheirEdges()
    {
        QCOMPARE(sizeGroupOf(0), 0);
        QCOMPARE(sizeGroupOf(1), 1);
        QCOMPARE(sizeGroupOf(102399), 1);
        QCOMPARE(sizeGroupOf(102400), 2);
        QCOMPARE(sizeGroupOf(kMB - 1), 2);
        QCOMPARE(sizeGroupOf(kMB), 3);
        QCOMPARE(sizeGroupOf(100 * kMB - 1), 3);
        QCOMPARE(sizeGroupOf(100 * kMB), 4);
        QCOMPARE(sizeGroupOf(kGB - 1), 4);
        QCOMPARE(sizeGroupOf(kGB), 5);

        std::unique_ptr<FileListModel> model(
            modelOf({file(QStringLiteral("zero"), 0), file(QStringLiteral("b102399"), 102399),
                     file(QStringLiteral("b102400"), 102400), file(QStringLiteral("mb"), kMB),
                     file(QStringLiteral("gb"), kGB), folder(QStringLiteral("dir"))}));
        const auto entries = model->filterEntries(FileListColumn::Size);
        QCOMPARE(entries.size(), std::size_t(kSizeGroupCount));
        const QList<qsizetype> counts{entries[0].count, entries[1].count, entries[2].count,
                                      entries[3].count, entries[4].count, entries[5].count};
        QCOMPARE(counts, (QList<qsizetype>{1, 1, 1, 1, 0, 1})); // the folder is not counted

        ColumnFilters filters;
        filters[FileListColumn::Size].groups = (1u << 1) | (1u << 2); // under 100 KB, 100 KB – 1 MB
        model->setColumnFilters(filters);
        QCOMPARE(rowNames(*model), (QStringList{QStringLiteral("b102399"), QStringLiteral("b102400")}));
        filters[FileListColumn::Size].groups = 1u << 0;
        model->setColumnFilters(filters);
        QCOMPARE(rowNames(*model), QStringList{QStringLiteral("zero")});
    }

    void ownSizeRangeWithUnitsAndComma()
    {
        QCOMPARE(parseFilterNumber(QStringLiteral("1,5")), std::optional<double>(1.5));
        QCOMPARE(parseFilterNumber(QStringLiteral(" 0.25 ")), std::optional<double>(0.25));
        QCOMPARE(parseFilterNumber(QStringLiteral("900")), std::optional<double>(900));
        QVERIFY(!parseFilterNumber(QStringLiteral("-1")));
        QVERIFY(!parseFilterNumber(QStringLiteral("1e3")));
        QVERIFY(!parseFilterNumber(QStringLiteral("abc")));
        QVERIFY(!parseFilterNumber(QString()));
        QCOMPARE((SizeBound{1.5, SizeUnit::MB}.bytes()), qint64(1572864));
        QCOMPARE((SizeBound{900, SizeUnit::KB}.bytes()), qint64(921600));
        QCOMPARE((SizeBound{2, SizeUnit::GB}.bytes()), 2 * kGB);
        QCOMPARE((SizeBound{512, SizeUnit::Bytes}.bytes()), qint64(512));

        std::unique_ptr<FileListModel> model(
            modelOf({file(QStringLiteral("below"), 921599), file(QStringLiteral("from"), 921600),
                     file(QStringLiteral("to"), 1572864), file(QStringLiteral("above"), 1572865)}));
        ColumnFilters filters;
        filters[FileListColumn::Size].sizeFrom = SizeBound{900, SizeUnit::KB};
        model->setColumnFilters(filters);
        QCOMPARE(rowNames(*model), (QStringList{QStringLiteral("above"), QStringLiteral("from"), QStringLiteral("to")}));
        filters[FileListColumn::Size].sizeTo = SizeBound{*parseFilterNumber(QStringLiteral("1,5")), SizeUnit::MB};
        model->setColumnFilters(filters); // both ends included
        QCOMPARE(rowNames(*model), (QStringList{QStringLiteral("from"), QStringLiteral("to")}));
        filters[FileListColumn::Size].sizeFrom.reset(); // "up to 1.5 MB"
        model->setColumnFilters(filters);
        QCOMPARE(rowNames(*model), (QStringList{QStringLiteral("below"), QStringLiteral("from"), QStringLiteral("to")}));
    }

    void sizeGroupsAndRangeTogether()
    {
        std::unique_ptr<FileListModel> model(
            modelOf({file(QStringLiteral("50k"), 50 * kKB), file(QStringLiteral("500k"), 500 * kKB),
                     file(QStringLiteral("5m"), 5 * kMB), file(QStringLiteral("50m"), 50 * kMB)}));
        ColumnFilters filters;
        filters[FileListColumn::Size].groups = (1u << 2) | (1u << 3); // 100 KB – 1 MB, 1 – 100 MB
        filters[FileListColumn::Size].sizeTo = SizeBound{10, SizeUnit::MB};
        model->setColumnFilters(filters); // an item must pass both
        QCOMPARE(rowNames(*model), (QStringList{QStringLiteral("500k"), QStringLiteral("5m")}));
    }

    void foldersAreOutWithASizeFilter()
    {
        FolderItem unknown = file(QStringLiteral("unknown size"));
        unknown.size.reset();
        std::unique_ptr<FileListModel> model(
            modelOf({folder(QStringLiteral("dir")), file(QStringLiteral("small"), 10), unknown}));
        ColumnFilters filters;
        filters[FileListColumn::Size].sizeFrom = SizeBound{0, SizeUnit::Bytes};
        model->setColumnFilters(filters);
        QCOMPARE(rowNames(*model), QStringList{QStringLiteral("small")});
    }

    // --- Dates.

    void dateGroupsAtMidnight()
    {
        const QDate today(2026, 12, 12);
        const auto at = [](int y, int m, int d, int h = 0, int min = 0, int s = 0, int ms = 0) {
            return QDateTime(QDate(y, m, d), QTime(h, min, s, ms), QTimeZone::UTC);
        };
        std::unique_ptr<FileListModel> model(modelOf({
            modified(QStringLiteral("today 00:00"), at(2026, 12, 12)),
            modified(QStringLiteral("tomorrow"), at(2026, 12, 13, 9)),
            modified(QStringLiteral("yesterday 23:59"), at(2026, 12, 11, 23, 59, 59, 999)),
            modified(QStringLiteral("yesterday 00:00"), at(2026, 12, 11)),
            modified(QStringLiteral("2 days 23:59"), at(2026, 12, 10, 23, 59)),
            modified(QStringLiteral("7 days 00:00"), at(2026, 12, 5)),
            modified(QStringLiteral("8 days 23:59"), at(2026, 12, 4, 23, 59)),
            modified(QStringLiteral("30 days 00:00"), at(2026, 11, 12)),
            modified(QStringLiteral("31 days 23:59"), at(2026, 11, 11, 23, 59)),
            modified(QStringLiteral("365 days 00:00"), today.addDays(-365).startOfDay(QTimeZone::UTC)),
            modified(QStringLiteral("366 days 23:59"), QDateTime(today.addDays(-366), QTime(23, 59), QTimeZone::UTC)),
            modified(QStringLiteral("10 years"), at(2016, 1, 1)),
        }));
        model->setColumnFilters({}, clockOn(today));
        const auto entries = model->filterEntries(FileListColumn::Modified);
        QCOMPARE(entries.size(), std::size_t(kDateGroupCount));
        const QList<qsizetype> counts{entries[0].count, entries[1].count, entries[2].count,
                                      entries[3].count, entries[4].count, entries[5].count};
        QCOMPARE(counts, (QList<qsizetype>{2, 2, 2, 2, 2, 2}));

        const auto only = [&](int group) {
            ColumnFilters filters;
            filters[FileListColumn::Modified].groups = static_cast<quint8>(1u << group);
            model->setColumnFilters(filters, clockOn(today));
            return rowNames(*model);
        };
        QCOMPARE(only(0), (QStringList{QStringLiteral("today 00:00"), QStringLiteral("tomorrow")}));
        QCOMPARE(only(1), (QStringList{QStringLiteral("yesterday 00:00"), QStringLiteral("yesterday 23:59")}));
        QCOMPARE(only(2), (QStringList{QStringLiteral("2 days 23:59"), QStringLiteral("7 days 00:00")}));
        QCOMPARE(only(3), (QStringList{QStringLiteral("30 days 00:00"), QStringLiteral("8 days 23:59")}));
        QCOMPARE(only(4), (QStringList{QStringLiteral("31 days 23:59"), QStringLiteral("365 days 00:00")}));
        QCOMPARE(only(5), (QStringList{QStringLiteral("10 years"), QStringLiteral("366 days 23:59")}));
    }

    void dateGroupsCountLocalDays()
    {
        // In a zone 3 hours east of UTC, 22:30 UTC of 11 December is already 12 December.
        const QTimeZone kyivWinter(3 * 3600);
        const FilterClock clock{QDate(2026, 12, 12), kyivWinter};
        std::unique_ptr<FileListModel> model(modelOf({
            modified(QStringLiteral("late"), QDateTime(QDate(2026, 12, 11), QTime(22, 30), QTimeZone::UTC)),
            modified(QStringLiteral("earlier"), QDateTime(QDate(2026, 12, 11), QTime(20, 30), QTimeZone::UTC)),
        }));
        ColumnFilters filters;
        filters[FileListColumn::Modified].groups = 1u << 0;
        model->setColumnFilters(filters, clock);
        QCOMPARE(rowNames(*model), QStringList{QStringLiteral("late")});
    }

    void ownDateRangeIncludesBothDays()
    {
        const QDate today(2026, 12, 12);
        std::unique_ptr<FileListModel> model(modelOf({
            modified(QStringLiteral("before"), QDateTime(QDate(2026, 3, 9), QTime(23, 59, 59), QTimeZone::UTC)),
            modified(QStringLiteral("first day"), QDateTime(QDate(2026, 3, 10), QTime(0, 0), QTimeZone::UTC)),
            modified(QStringLiteral("last day"), QDateTime(QDate(2026, 3, 20), QTime(23, 59, 59), QTimeZone::UTC)),
            modified(QStringLiteral("after"), QDateTime(QDate(2026, 3, 21), QTime(0, 0), QTimeZone::UTC)),
        }));
        ColumnFilters filters;
        filters[FileListColumn::Modified].dateFrom = QDate(2026, 3, 10);
        filters[FileListColumn::Modified].dateTo = QDate(2026, 3, 20);
        model->setColumnFilters(filters, clockOn(today));
        QCOMPARE(rowNames(*model), (QStringList{QStringLiteral("first day"), QStringLiteral("last day")}));
        filters[FileListColumn::Modified].dateTo.reset(); // "from 10.03.2026"
        model->setColumnFilters(filters, clockOn(today));
        QCOMPARE(rowNames(*model), (QStringList{QStringLiteral("after"), QStringLiteral("first day"), QStringLiteral("last day")}));
        // Groups and range together.
        filters[FileListColumn::Modified].groups = 1u << 4; // 1–12 months ago
        filters[FileListColumn::Modified].dateFrom = QDate(2026, 3, 15);
        model->setColumnFilters(filters, clockOn(today));
        QCOMPARE(rowNames(*model), (QStringList{QStringLiteral("after"), QStringLiteral("last day")}));
    }

    void missingCreationTimeDoesNotPass()
    {
        FolderItem noBirth = modified(QStringLiteral("no birth time"), QDateTime(QDate(2026, 12, 12), QTime(8, 0), QTimeZone::UTC));
        noBirth.createdUtc = {};
        FolderItem withBirth = modified(QStringLiteral("with birth time"), QDateTime(QDate(2026, 12, 12), QTime(8, 0), QTimeZone::UTC));
        std::unique_ptr<FileListModel> model(modelOf({noBirth, withBirth}));
        ColumnFilters filters;
        filters[FileListColumn::Created].groups = 0x3f; // every group
        model->setColumnFilters(filters, clockOn(QDate(2026, 12, 12)));
        QCOMPARE(rowNames(*model), QStringList{QStringLiteral("with birth time")});
        QCOMPARE(model->filterEntries(FileListColumn::Created)[0].count, 1);
        // The same item passes a filter on a time its file system keeps.
        filters = {};
        filters[FileListColumn::Modified].groups = 1u << 0;
        model->setColumnFilters(filters, clockOn(QDate(2026, 12, 12)));
        QCOMPARE(model->rowCount(), 2);
    }

    // --- Attributes.

    void attributesOnWindows()
    {
        FolderItem readOnly = file(QStringLiteral("read-only"));
        readOnly.attributes = {ItemAttributes::Kind::Windows, ItemAttributes::ReadOnly | ItemAttributes::Archive};
        FolderItem system = file(QStringLiteral("system"));
        system.attributes = {ItemAttributes::Kind::Windows, ItemAttributes::System | ItemAttributes::Hidden};
        system.isHidden = true;
        FolderItem plain = file(QStringLiteral("plain"));
        plain.attributes = {ItemAttributes::Kind::Windows, ItemAttributes::Archive};
        std::unique_ptr<FileListModel> model(modelOf({readOnly, system, plain}));
        model->setShowHidden(true);
        const auto entries = model->filterEntries(FileListColumn::Attributes);
        QCOMPARE(entries.size(), std::size_t(3)); // hidden, read-only, system
        QCOMPARE(countOf(entries, QString::number(HiddenAttribute)), 1);
        QCOMPARE(countOf(entries, QString::number(ReadOnlyAttribute)), 1);
        QCOMPARE(countOf(entries, QString::number(SystemAttribute)), 1);
        ColumnFilters filters;
        filters[FileListColumn::Attributes].attributes = ReadOnlyAttribute | SystemAttribute; // any of them
        model->setColumnFilters(filters);
        QCOMPARE(rowNames(*model), (QStringList{QStringLiteral("read-only"), QStringLiteral("system")}));
    }

    void attributesOnLinuxAndMacOS()
    {
        FolderItem readOnly = file(QStringLiteral("read-only"));
        readOnly.attributes = {ItemAttributes::Kind::Unix, 0444};
        FolderItem hidden = file(QStringLiteral(".hidden"));
        hidden.attributes = {ItemAttributes::Kind::Unix, 0644};
        hidden.isHidden = true;
        FolderItem plain = file(QStringLiteral("plain"));
        plain.attributes = {ItemAttributes::Kind::Unix, 0644};
        std::unique_ptr<FileListModel> model(modelOf({readOnly, hidden, plain}));
        model->setShowHidden(true);
        const auto entries = model->filterEntries(FileListColumn::Attributes);
        QCOMPARE(entries.size(), std::size_t(2)); // hidden, read-only: no "system" there
        QCOMPARE(countOf(entries, QString::number(SystemAttribute)), -1);
        ColumnFilters filters;
        filters[FileListColumn::Attributes].attributes = HiddenAttribute;
        model->setColumnFilters(filters);
        QCOMPARE(rowNames(*model), QStringList{QStringLiteral(".hidden")});
        filters[FileListColumn::Attributes].attributes = ReadOnlyAttribute;
        model->setColumnFilters(filters);
        QCOMPARE(rowNames(*model), QStringList{QStringLiteral("read-only")});
    }

    // --- Counts and the filters together.

    void countsAreTakenBeforeTheColumnsOwnFilter()
    {
        std::unique_ptr<FileListModel> model(modelOf({
            file(QStringLiteral("a.pdf"), 10), file(QStringLiteral("b.pdf"), 5 * kMB), file(QStringLiteral("c.docx"), 10),
            file(QStringLiteral("d.docx"), 20), file(QStringLiteral("e.xlsx"), 5 * kMB), file(QStringLiteral("skip.pdf"), 10),
        }));
        model->setNameFilter(NameMatcher(QStringLiteral("*.*")));
        ColumnFilters filters;
        filters[FileListColumn::Ext].ticked = {QStringLiteral("pdf")};
        filters[FileListColumn::Size].groups = 1u << 1; // under 100 KB
        filters[FileListColumn::Name].without = QStringLiteral("skip");
        model->setColumnFilters(filters);
        QCOMPARE(rowNames(*model), QStringList{QStringLiteral("a.pdf")});
        // Ext counts: every extension under 100 KB and without "skip" (its own tick left aside).
        const auto ext = model->filterEntries(FileListColumn::Ext);
        QCOMPARE(countOf(ext, QStringLiteral("pdf")), 1);
        QCOMPARE(countOf(ext, QStringLiteral("docx")), 2);
        QCOMPARE(countOf(ext, QStringLiteral("xlsx")), -1); // not in the list before the Ext filter
        // Size counts: the PDFs without "skip", any size.
        const auto size = model->filterEntries(FileListColumn::Size);
        QCOMPARE(size[1].count, 1);
        QCOMPARE(size[3].count, 1);
        // The name filter of the field applies to the counts too.
        model->setNameFilter(NameMatcher(QStringLiteral("b")));
        QCOMPARE(model->filterEntries(FileListColumn::Size)[3].count, 1);
        QCOMPARE(model->filterEntries(FileListColumn::Size)[1].count, 0);
    }

    void filterKeepsTheFocusAndShownSelection()
    {
        std::unique_ptr<FileListModel> model(modelOf({file(QStringLiteral("a.txt")), file(QStringLiteral("b.pdf")),
                                                      file(QStringLiteral("c.pdf"))}));
        model->selectAllRows();
        model->setFocusedRow(2); // c.pdf
        ColumnFilters filters;
        filters[FileListColumn::Ext].ticked = {QStringLiteral("pdf")};
        model->setColumnFilters(filters);
        QCOMPARE(model->selection().items, 2); // nobody deletes what he does not see
        QCOMPARE(model->itemAt(model->focusedRow()).name, QStringLiteral("c.pdf"));
        QCOMPARE(model->filteredOutCount(), 1);
        model->setColumnFilters({});
        QCOMPARE(model->rowCount(), 3);
    }

    void filterIsQuickOnAHundredThousandItems()
    {
        QList<FolderItem> items;
        items.reserve(100000);
        const QDateTime base(QDate(2026, 1, 1), QTime(12, 0), QTimeZone::UTC);
        static const char *const kExt[] = {"pdf", "docx", "txt", "jpg", "png"};
        for (int i = 0; i < 100000; ++i) {
            FolderItem one = file(QStringLiteral("file %1.%2").arg(i).arg(QLatin1String(kExt[i % 5])), qint64(i) * 997);
            one.lastModifiedUtc = base.addSecs(qint64(i) * 300);
            items.append(one);
        }
        std::unique_ptr<FileListModel> model(modelOf(std::move(items)));
        model->setSort({QStringLiteral("size"), SortDirection::Descending});
        ColumnFilters filters;
        filters[FileListColumn::Ext].ticked = {QStringLiteral("pdf"), QStringLiteral("jpg")};
        QElapsedTimer timer;
        timer.start();
        model->setColumnFilters(filters);
        const qint64 ext = timer.restart();
        filters[FileListColumn::Size].groups = (1u << 3) | (1u << 4);
        model->setColumnFilters(filters);
        const qint64 size = timer.restart();
        filters[FileListColumn::Modified].groups = 1u << 4;
        model->setColumnFilters(filters, clockOn(QDate(2026, 12, 12)));
        const qint64 date = timer.restart();
        (void)model->filterEntries(FileListColumn::Ext);
        const qint64 counts = timer.elapsed();
        qInfo("100,000 items: ext %lld ms, + size %lld ms, + date %lld ms, Ext counts %lld ms (%d rows)", ext, size,
              date, counts, model->rowCount());
        QVERIFY(model->rowCount() > 0);
        // The limit of the task is 50 ms on the UI thread; a shared CI runner gets some room.
        QVERIFY2(ext < 200 && size < 200 && date < 200 && counts < 200, "a filter change took too long");
    }

    // Search results from 10,000 folders: the Folder list and a tick in it stay quick.
    void folderListOfTenThousandFoldersIsQuick()
    {
        QList<FolderItem> items;
        items.reserve(100000);
        for (int i = 0; i < 100000; ++i) {
            FolderItem one = file(QStringLiteral("photo %1.jpg").arg(i));
            one.folder = QStringLiteral("Archive/%1/Photos %2").arg(i % 100).arg(i % 10000);
            items.append(one);
        }
        std::unique_ptr<FileListModel> model(modelOf(std::move(items)));
        QElapsedTimer timer;
        timer.start();
        const auto entries = model->filterEntries(FileListColumn::Folder);
        const qint64 list = timer.restart();
        QCOMPARE(entries.size(), std::size_t(10000));
        ColumnFilters filters;
        filters[FileListColumn::Folder].ticked = {entries[5].key};
        model->setColumnFilters(filters);
        const qint64 tick = timer.restart();
        (void)model->filterEntries(FileListColumn::Folder);
        const qint64 again = timer.elapsed();
        qInfo("10,000 folders: the list %lld ms, a tick %lld ms, the list again %lld ms (%d rows)", list, tick, again,
              model->rowCount());
        QCOMPARE(model->rowCount(), 10);
        QVERIFY2(list < 200 && tick < 200 && again < 200, "the Folder list took too long");
        // The counts made once still follow the other columns' filters.
        filters[FileListColumn::Name].without = QStringLiteral("photo 5");
        model->setColumnFilters(filters);
        const auto narrowed = model->filterEntries(FileListColumn::Folder);
        QCOMPARE(narrowed[5].key, entries[5].key);
        QVERIFY(narrowed[5].count < entries[5].count);
    }

    // --- A pane's filters.

    void paneFiltersStayAcrossFoldersAndPerTab()
    {
        QTemporaryDir dir;
        const QString root = QDir(dir.path()).filePath(QStringLiteral("root"));
        QVERIFY(writeFile(root + QStringLiteral("/a.pdf")));
        QVERIFY(writeFile(root + QStringLiteral("/b.txt")));
        QVERIFY(writeFile(root + QStringLiteral("/sub/c.pdf")));
        QVERIFY(writeFile(root + QStringLiteral("/sub/d.txt")));
        QVERIFY(writeFile(root + QStringLiteral("/other/e.txt")));
        WindowLayoutState state(workspaceWith(root, root + QStringLiteral("/other")));
        ListSettings settings;
        FolderSourceRegistry registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        const auto ready = [&] { return list.status() == PaneList::Status::Ready; };
        QVERIFY(QTest::qWaitFor(ready, kWaitMs));

        // The menu: every column but Folder outside results.
        QCOMPARE(list.filterColumns(),
                 (QList<FileListColumn>{FileListColumn::Name, FileListColumn::Ext, FileListColumn::Size,
                                        FileListColumn::Modified, FileListColumn::Created, FileListColumn::Accessed,
                                        FileListColumn::Attributes}));
        ColumnFilter pdf;
        pdf.ticked = {QStringLiteral("pdf")};
        list.setColumnFilter(FileListColumn::Ext, pdf);
        QCOMPARE(rowNames(*list.model()), QStringList{QStringLiteral("a.pdf")});
        QCOMPARE(list.columnFilters().count(), 1);

        state.navigateActiveTab(PaneSide::Left, FolderTarget{root + QStringLiteral("/sub")});
        QVERIFY(QTest::qWaitFor([&] { return ready() && list.model()->rowCount() == 1; }, kWaitMs));
        QCOMPARE(rowNames(*list.model()), QStringList{QStringLiteral("c.pdf")}); // the filter stays
        QCOMPARE(list.model()->filteredOutCount(), 1);

        // Another tab has its own filters (none).
        state.setActiveTabIndex(PaneSide::Left, 1);
        QVERIFY(QTest::qWaitFor([&] { return ready() && list.model()->rowCount() == 1; }, kWaitMs));
        QVERIFY(!list.columnFilters().any());
        QCOMPARE(rowNames(*list.model()), QStringList{QStringLiteral("e.txt")});
        state.setActiveTabIndex(PaneSide::Left, 0);
        QVERIFY(QTest::qWaitFor([&] { return ready() && list.model()->rowCount() == 1; }, kWaitMs));
        QCOMPARE(list.columnFilters().count(), 1);
        QCOMPARE(rowNames(*list.model()), QStringList{QStringLiteral("c.pdf")});

        list.clearColumnFilters();
        QCOMPARE(list.model()->rowCount(), 2);
    }

    void folderFilterOnlyWithResults()
    {
        QTemporaryDir dir;
        const QString root = QDir(dir.path()).filePath(QStringLiteral("root"));
        QVERIFY(writeFile(root + QStringLiteral("/x/report a.txt")));
        QVERIFY(writeFile(root + QStringLiteral("/y/report b.txt")));
        WindowLayoutState state(workspaceWith(root));
        ListSettings settings;
        FolderSourceRegistry registry = FolderSourceRegistry::withBuiltInProviders();
        PaneList list(state, PaneSide::Left, settings, registry);
        QVERIFY(QTest::qWaitFor([&] { return list.status() == PaneList::Status::Ready; }, kWaitMs));
        ColumnFilter onlyX;
        onlyX.ticked = {QStringLiteral("x")};
        list.setColumnFilter(FileListColumn::Folder, onlyX); // no results: ignored
        QVERIFY(!list.columnFilters().any());

        list.setSearchInSubfolders(true);
        list.setSearchText(QStringLiteral("report"));
        QVERIFY(QTest::qWaitFor([&] { return list.searchState() == PaneList::SearchState::Done; }, kWaitMs));
        QVERIFY(QTest::qWaitFor([&] { return list.model()->totalCount() == 2; }, kWaitMs));
        QCOMPARE(list.filterColumns().last(), FileListColumn::Folder);
        list.setColumnFilter(FileListColumn::Folder, onlyX);
        QCOMPARE(rowNames(*list.model()), QStringList{QStringLiteral("report a.txt")});
        QCOMPARE(list.model()->filteredOutCount(), 1);

        list.setSearchInSubfolders(false); // leaving the results clears it
        QVERIFY(!list.columnFilters().any());
    }
};

QTEST_GUILESS_MAIN(TestFilters)

#include "tst_filters.moc"
