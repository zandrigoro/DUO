// Task 036: the words of the filters by column (button, chips, ready groups), in English and in
// Ukrainian: neighbouring size groups make one range, own ranges read "from 900 KB", "up to 20 MB",
// "1 MB – 20 MB", dates are in the short format of the system.

#include <QCoreApplication>
#include <QLocale>
#include <QTest>
#include <QTranslator>

#include "filter_texts.h"

using duo::app::FilterTexts;
using namespace duo::core;

namespace {

quint8 groupsOf(std::initializer_list<int> groups)
{
    quint8 bits = 0;
    for (const int group : groups)
        bits = quint8(bits | (1u << group));
    return bits;
}

ColumnFilter sizeGroups(std::initializer_list<int> groups)
{
    ColumnFilter filter;
    filter.groups = groupsOf(groups);
    return filter;
}

} // namespace

class TestFilterTexts : public QObject
{
    Q_OBJECT

    QTranslator m_translator;
    bool m_loaded = false;

    void useLanguage(const char *language)
    {
        if (m_loaded) {
            QCoreApplication::removeTranslator(&m_translator);
            m_loaded = false;
        }
        if (QByteArray(language) == "en")
            return; // the source texts
        QVERIFY(m_translator.load(QStringLiteral(":/i18n/duo_%1.qm").arg(QLatin1String(language))));
        QVERIFY(QCoreApplication::installTranslator(&m_translator));
        m_loaded = true;
    }

    QString size(const ColumnFilter &filter, const QLocale &locale) const
    {
        return FilterTexts::value(FileListColumn::Size, filter, locale);
    }

private slots:
    void cleanup() { useLanguage("en"); }

    void buttonAndMenu()
    {
        QCOMPARE(FilterTexts::button(0), QStringLiteral("Filters"));
        QCOMPARE(FilterTexts::button(3), QStringLiteral("Filters (3)"));
        QCOMPARE(FilterTexts::clearAll(), QStringLiteral("Clear all filters"));
        useLanguage("uk");
        QCOMPARE(FilterTexts::button(0), QStringLiteral("Фільтри"));
        QCOMPARE(FilterTexts::button(3), QStringLiteral("Фільтри (3)"));
        QCOMPARE(FilterTexts::notShown(), QStringLiteral("(не видно)"));
        QCOMPARE(FilterTexts::clearAll(), QStringLiteral("Скинути всі фільтри"));
        QCOMPARE(FilterTexts::allFilters(), QStringLiteral("Усі фільтри"));
    }

    void sizeGroupsMergeIntoOneRange()
    {
        const QLocale en(QLocale::English, QLocale::UnitedStates);
        QCOMPARE(size(sizeGroups({3}), en), QStringLiteral("1 – 100 MB"));         // one group: its own words
        QCOMPARE(size(sizeGroups({2, 3}), en), QStringLiteral("100 KB – 100 MB"));
        QCOMPARE(size(sizeGroups({3, 4, 5}), en), QStringLiteral("over 1 MB"));     // up to the top
        QCOMPARE(size(sizeGroups({1, 2, 3, 4, 5}), en), QStringLiteral("not empty")); // everything but empty
        QCOMPARE(size(sizeGroups({0, 1, 2}), en), QStringLiteral("under 1 MB"));    // from the bottom
        QCOMPARE(size(sizeGroups({0, 1, 2, 3, 4, 5}), en), QStringLiteral("any size"));
        QCOMPARE(size(sizeGroups({0, 3, 4}), en), QStringLiteral("empty (0 B), 1 MB – 1 GB"));
        QCOMPARE(FilterTexts::chip(QStringLiteral("Size"), size(sizeGroups({3, 4, 5}), en)),
                 QStringLiteral("Size: over 1 MB"));

        useLanguage("uk");
        const QLocale uk(QLocale::Ukrainian, QLocale::Ukraine);
        QCOMPARE(size(sizeGroups({3}), uk), QStringLiteral("1 – 100 МБ"));
        QCOMPARE(size(sizeGroups({2, 3}), uk), QStringLiteral("100 кБ – 100 МБ"));
        QCOMPARE(size(sizeGroups({1, 2, 3, 4, 5}), uk), QStringLiteral("непорожні"));
        QCOMPARE(size(sizeGroups({3, 4, 5}), uk), QStringLiteral("понад 1 МБ"));
        QCOMPARE(size(sizeGroups({0, 1, 2}), uk), QStringLiteral("до 1 МБ"));
        QCOMPARE(size(sizeGroups({0, 1, 2, 3, 4, 5}), uk), QStringLiteral("будь-який розмір"));
        QCOMPARE(size(sizeGroups({0, 3, 4}), uk), QStringLiteral("порожні (0 Б), 1 МБ – 1 ГБ"));
        QCOMPARE(FilterTexts::chip(QStringLiteral("Розмір"), size(sizeGroups({3, 4, 5}), uk)),
                 QStringLiteral("Розмір: понад 1 МБ"));
    }

    void ownSizeRange()
    {
        const QLocale en(QLocale::English, QLocale::UnitedStates);
        ColumnFilter from;
        from.sizeFrom = SizeBound{900, SizeUnit::KB};
        QCOMPARE(size(from, en), QStringLiteral("from 900 KB"));
        ColumnFilter to;
        to.sizeTo = SizeBound{20, SizeUnit::MB};
        QCOMPARE(size(to, en), QStringLiteral("up to 20 MB"));
        ColumnFilter both;
        both.sizeFrom = SizeBound{1, SizeUnit::MB};
        both.sizeTo = SizeBound{20, SizeUnit::MB};
        QCOMPARE(size(both, en), QStringLiteral("1 MB – 20 MB"));
        ColumnFilter half;
        half.sizeFrom = SizeBound{1.5, SizeUnit::GB};
        QCOMPARE(size(half, en), QStringLiteral("from 1.5 GB"));
        ColumnFilter mixed = to;
        mixed.groups = groupsOf({0});
        QCOMPARE(size(mixed, en), QStringLiteral("empty (0 B); up to 20 MB"));

        useLanguage("uk");
        const QLocale uk(QLocale::Ukrainian, QLocale::Ukraine);
        QCOMPARE(size(from, uk), QStringLiteral("від 900 кБ"));
        QCOMPARE(size(to, uk), QStringLiteral("до 20 МБ"));
        QCOMPARE(size(both, uk), QStringLiteral("1 МБ – 20 МБ"));
        QCOMPARE(size(half, uk), QStringLiteral("від 1,5 ГБ")); // the comma of the locale
        QCOMPARE(size(mixed, uk), QStringLiteral("порожні (0 Б); до 20 МБ"));
    }

    void datesInTheShortFormat()
    {
        const QDate first(2026, 12, 1);
        const QDate last(2026, 12, 5);
        ColumnFilter groups;
        groups.groups = groupsOf({0, 4});
        ColumnFilter from;
        from.dateFrom = first;
        ColumnFilter to;
        to.dateTo = last;
        ColumnFilter both;
        both.dateFrom = first;
        both.dateTo = last;
        ColumnFilter oneDay;
        oneDay.dateFrom = first;
        oneDay.dateTo = first;

        const QLocale en(QLocale::English, QLocale::UnitedStates);
        const QString enFirst = en.toString(first, QLocale::ShortFormat);
        const QString enLast = en.toString(last, QLocale::ShortFormat);
        const auto date = [](const ColumnFilter &filter, const QLocale &locale) {
            return FilterTexts::value(FileListColumn::Modified, filter, locale);
        };
        QCOMPARE(date(groups, en), QStringLiteral("today, 1–12 months ago"));
        QCOMPARE(date(from, en), QStringLiteral("from ") + enFirst);
        QCOMPARE(date(to, en), QStringLiteral("up to ") + enLast);
        QCOMPARE(date(both, en), enFirst + QStringLiteral(" – ") + enLast);
        QCOMPARE(date(oneDay, en), enFirst);

        useLanguage("uk");
        const QLocale uk(QLocale::Ukrainian, QLocale::Ukraine);
        const QString ukFirst = uk.toString(first, QLocale::ShortFormat);
        const QString ukLast = uk.toString(last, QLocale::ShortFormat);
        QCOMPARE(date(groups, uk), QStringLiteral("сьогодні, 1–12 місяців тому"));
        QCOMPARE(date(from, uk), QStringLiteral("з ") + ukFirst);
        QCOMPARE(date(to, uk), QStringLiteral("по ") + ukLast);
        QCOMPARE(date(both, uk), ukFirst + QStringLiteral(" – ") + ukLast);
    }

    void namesListsAndAttributes()
    {
        const QLocale en(QLocale::English, QLocale::UnitedStates);
        ColumnFilter name;
        name.without = QStringLiteral("copy");
        ColumnFilter ext;
        ext.ticked = {QStringLiteral("pdf"), QStringLiteral("docx"), QString()};
        ColumnFilter attributes;
        attributes.attributes = quint8(HiddenAttribute | ReadOnlyAttribute);
        QCOMPARE(FilterTexts::value(FileListColumn::Name, name, en), QStringLiteral("without “copy”"));
        QCOMPARE(FilterTexts::value(FileListColumn::Ext, ext, en), QStringLiteral("(no extension), docx, pdf"));
        QCOMPARE(FilterTexts::value(FileListColumn::Attributes, attributes, en), QStringLiteral("hidden, read-only"));
        QCOMPARE(FilterTexts::value(FileListColumn::Ext, ColumnFilter{}, en), QString()); // not set

        useLanguage("uk");
        const QLocale uk(QLocale::Ukrainian, QLocale::Ukraine);
        QCOMPARE(FilterTexts::value(FileListColumn::Name, name, uk), QStringLiteral("без «copy»"));
        QCOMPARE(FilterTexts::value(FileListColumn::Ext, ext, uk), QStringLiteral("(без розширення), docx, pdf"));
        QCOMPARE(FilterTexts::value(FileListColumn::Attributes, attributes, uk),
                 QStringLiteral("приховані, лише для читання"));
        QCOMPARE(FilterTexts::removeFilter(QStringLiteral("Розмір: понад 1 МБ")),
                 QStringLiteral("Прибрати фільтр «Розмір: понад 1 МБ»"));
    }
};

QTEST_GUILESS_MAIN(TestFilterTexts)
#include "tst_filter_texts.moc"
