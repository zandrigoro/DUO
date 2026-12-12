#include "filter_texts.h"

#include <QDir>
#include <QStringList>

namespace duo::app {

using core::FileListColumn;
using core::FilterKind;

QString FilterTexts::button(int count)
{
    //: The button of the search row that opens the filters by column (a ▾ is painted after it).
    if (count <= 0)
        return tr("Filters");
    //: The Filters button while some are set. %1: how many columns have a filter.
    return tr("Filters (%1)").arg(count);
}

QString FilterTexts::notShown()
{
    //: Grey on a row of the Filters menu: the pane does not show this column now.
    return tr("(not shown)");
}

QString FilterTexts::clearAll()
{
    return tr("Clear all filters");
}

QString FilterTexts::allFilters()
{
    //: The button at the end of the chips when some of them do not fit: lists every filter.
    return tr("All filters");
}

QString FilterTexts::removeFilter(const QString &chip)
{
    //: Accessible name of ✕ on a chip or a menu row. %1: the chip, such as "Size: over 1 MB".
    return tr("Remove the filter “%1”").arg(chip);
}

QString FilterTexts::contains()
{
    //: Name filter options: the text the names must contain; it is the text of the search field.
    return tr("Contains (same as the search field):");
}

QString FilterTexts::doesNotContain()
{
    //: Name filter options: names with this text are left out.
    return tr("Does not contain:");
}

QString FilterTexts::findInList()
{
    //: The field above a long list of check boxes in the filter options.
    return tr("Find in the list");
}

QString FilterTexts::all()
{
    //: Under a list of check boxes: tick all of them.
    return tr("all", "filter list: tick all");
}

QString FilterTexts::none()
{
    //: Under a list of check boxes: tick none of them.
    return tr("none", "filter list: tick none");
}

QString FilterTexts::ownRange()
{
    //: Size and date filter options: above the "from" and "to" fields.
    return tr("Or your own range:");
}

QString FilterTexts::clear()
{
    //: Under the size or date filter options: removes this filter.
    return tr("Clear", "filter options: remove this filter");
}

QString FilterTexts::sizeFrom()
{
    //: The lower end of the own size range (a field follows).
    return tr("from", "size range field");
}

QString FilterTexts::sizeTo()
{
    //: The upper end of the own size range (a field follows).
    return tr("to", "size range field");
}

QString FilterTexts::dateFrom()
{
    //: The first day of the own date range (a date field follows).
    return tr("from", "date range field");
}

QString FilterTexts::dateTo()
{
    //: The last day of the own date range (a date field follows).
    return tr("to", "date range field");
}

QString FilterTexts::sizeGroup(int group)
{
    switch (group) {
    case 0:
        //: Size filter group: files of 0 bytes.
        return tr("empty (0 B)");
    case 1:
        return tr("under 100 KB");
    case 2:
        return tr("100 KB – 1 MB");
    case 3:
        return tr("1 – 100 MB");
    case 4:
        return tr("100 MB – 1 GB");
    case 5:
        return tr("over 1 GB");
    default:
        return {};
    }
}

QString FilterTexts::dateGroup(int group)
{
    switch (group) {
    case 0:
        //: Date filter group: changed (created, opened) today.
        return tr("today");
    case 1:
        return tr("yesterday");
    case 2:
        return tr("2–7 days ago");
    case 3:
        return tr("8–30 days ago");
    case 4:
        //: Date filter group: 31 to 365 days ago.
        return tr("1–12 months ago");
    case 5:
        return tr("over a year ago");
    default:
        return {};
    }
}

QString FilterTexts::attribute(quint8 bit)
{
    switch (bit) {
    case core::HiddenAttribute:
        //: Attributes filter: hidden files and folders.
        return tr("hidden");
    case core::ReadOnlyAttribute:
        return tr("read-only");
    case core::SystemAttribute:
        //: Attributes filter (Windows): system files.
        return tr("system");
    default:
        return {};
    }
}

QString FilterTexts::sizeUnit(core::SizeUnit unit)
{
    switch (unit) {
    case core::SizeUnit::Bytes:
        //: Size unit in the size filter: bytes.
        return tr("B", "size unit");
    case core::SizeUnit::KB:
        return tr("KB", "size unit");
    case core::SizeUnit::MB:
        return tr("MB", "size unit");
    case core::SizeUnit::GB:
        return tr("GB", "size unit");
    }
    return {};
}

QString FilterTexts::noExtension()
{
    //: Ext filter: the entry for files without an extension (and folders).
    return tr("(no extension)");
}

QString FilterTexts::listLabel(FileListColumn column, const QString &key, const QString &label,
                               const QString &startFolderName)
{
    if (!key.isEmpty())
        return label.isEmpty() ? key : label;
    if (column == FileListColumn::Ext)
        return noExtension();
    //: Folder filter: the entry for the folder the search started in, when its name is unknown.
    return startFolderName.isEmpty() ? tr("(the folder searched)") : startFolderName;
}

QString FilterTexts::sizeText(qint64 bytes, const QLocale &locale)
{
    static constexpr core::SizeUnit kUnits[] = {core::SizeUnit::GB, core::SizeUnit::MB, core::SizeUnit::KB};
    for (const core::SizeUnit unit : kUnits) {
        const qint64 size = core::sizeUnitBytes(unit);
        if (bytes >= size && bytes % size == 0)
            return boundText({static_cast<double>(bytes / size), unit}, locale);
    }
    return boundText({static_cast<double>(bytes), core::SizeUnit::Bytes}, locale);
}

QString FilterTexts::boundText(const core::SizeBound &bound, const QLocale &locale)
{
    //: A size in the filter chips: %1 the number, %2 the unit ("900 KB").
    return tr("%1 %2", "number and size unit")
        .arg(locale.toString(bound.amount, 'f', QLocale::FloatingPointShortest), sizeUnit(bound.unit));
}

QString FilterTexts::sizeGroups(quint8 groups, const QLocale &locale)
{
    // Neighbouring ticked groups make one range: "100 KB – 1 MB" and "1 – 100 MB" give
    // "100 KB – 100 MB"; up to the top group, "over 100 KB".
    QStringList parts;
    int group = 0;
    while (group < core::kSizeGroupCount) {
        if (!(groups & (1u << group))) {
            ++group;
            continue;
        }
        const int first = group;
        while (group + 1 < core::kSizeGroupCount && (groups & (1u << (group + 1))))
            ++group;
        const int last = group;
        ++group;
        if (first == last) {
            parts << sizeGroup(first);
        } else if (last == core::kSizeGroupCount - 1) {
            if (first == 0)
                //: Size filter chip when every size group is ticked.
                parts << tr("any size");
            else if (first == 1)
                //: Size filter chip when all groups except empty files are ticked.
                parts << tr("not empty");
            else
                //: Size filter chip: ticked groups up to the top one. %1: a size such as "100 KB".
                parts << tr("over %1", "size groups").arg(sizeText(core::sizeGroupStart(first), locale));
        } else if (first <= 1) {
            //: Size filter chip: ticked groups from the bottom. %1: a size such as "1 MB".
            parts << tr("under %1", "size groups").arg(sizeText(core::sizeGroupStart(last + 1), locale));
        } else {
            //: Size filter chip: neighbouring ticked groups as one range. %1, %2: sizes.
            parts << tr("%1 – %2", "size range")
                         .arg(sizeText(core::sizeGroupStart(first), locale),
                              sizeText(core::sizeGroupStart(last + 1), locale));
        }
    }
    return parts.join(QStringLiteral(", "));
}

QString FilterTexts::value(FileListColumn column, const core::ColumnFilter &filter, const QLocale &locale,
                           const QString &startFolderName)
{
    if (!filter.isSet())
        return {};
    switch (core::filterKind(column)) {
    case FilterKind::Name:
        //: Name filter chip. %1: the text names must not contain.
        return tr("without “%1”").arg(filter.without);
    case FilterKind::List: {
        QStringList keys(filter.ticked.cbegin(), filter.ticked.cend());
        keys.sort(Qt::CaseInsensitive);
        QStringList labels;
        for (const QString &key : keys)
            labels << listLabel(column, key,
                                column == FileListColumn::Folder ? QDir::toNativeSeparators(key) : key,
                                startFolderName);
        return labels.join(QStringLiteral(", "));
    }
    case FilterKind::Attributes: {
        QStringList labels;
        for (const quint8 bit : {core::HiddenAttribute, core::ReadOnlyAttribute, core::SystemAttribute}) {
            if (filter.attributes & bit)
                labels << attribute(bit);
        }
        return labels.join(QStringLiteral(", "));
    }
    case FilterKind::Size: {
        QString range;
        if (filter.sizeFrom && filter.sizeTo)
            range = tr("%1 – %2", "size range").arg(boundText(*filter.sizeFrom, locale), boundText(*filter.sizeTo, locale));
        else if (filter.sizeFrom)
            //: Size filter chip: the own range has only a lower end. %1: a size such as "900 KB".
            range = tr("from %1", "size").arg(boundText(*filter.sizeFrom, locale));
        else if (filter.sizeTo)
            //: Size filter chip: the own range has only an upper end. %1: a size such as "20 MB".
            range = tr("up to %1", "size").arg(boundText(*filter.sizeTo, locale));
        const QString groups = sizeGroups(filter.groups, locale);
        if (groups.isEmpty() || range.isEmpty())
            return groups.isEmpty() ? range : groups;
        //: A size or date filter chip with ready groups and an own range. %1: the groups, %2: the range.
        return tr("%1; %2", "groups and range").arg(groups, range);
    }
    case FilterKind::Date: {
        QStringList groups;
        for (int group = 0; group < core::kDateGroupCount; ++group) {
            if (filter.groups & (1u << group))
                groups << dateGroup(group);
        }
        QString range;
        const auto day = [&locale](const QDate &date) { return locale.toString(date, QLocale::ShortFormat); };
        if (filter.dateFrom && filter.dateTo)
            range = *filter.dateFrom == *filter.dateTo
                        ? day(*filter.dateFrom)
                        //: Date filter chip: the own range of days. %1: the first day, %2: the last day.
                        : tr("%1 – %2", "date range").arg(day(*filter.dateFrom), day(*filter.dateTo));
        else if (filter.dateFrom)
            //: Date filter chip: the own range has only a first day. %1: a date.
            range = tr("from %1", "date").arg(day(*filter.dateFrom));
        else if (filter.dateTo)
            //: Date filter chip: the own range has only a last day. %1: a date.
            range = tr("up to %1", "date").arg(day(*filter.dateTo));
        const QString joined = groups.join(QStringLiteral(", "));
        if (joined.isEmpty() || range.isEmpty())
            return joined.isEmpty() ? range : joined;
        return tr("%1; %2", "groups and range").arg(joined, range);
    }
    }
    return {};
}

QString FilterTexts::chip(const QString &columnName, const QString &value)
{
    //: A filter chip next to the search field. %1: the column, %2: the filter ("Size: over 1 MB").
    return tr("%1: %2", "filter chip").arg(columnName, value);
}

} // namespace duo::app
