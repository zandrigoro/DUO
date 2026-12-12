#pragma once

#include "duo/core/search/column_filters.h"

#include <QCoreApplication>
#include <QLocale>
#include <QString>

namespace duo::app {

// The words of the filters by column (task 036): the Filters button, the menu, the options and
// the chips. Qt Core only, so a test can check them in English and Ukrainian. Numbers and dates
// in `locale` (the UI language).
class FilterTexts
{
    Q_DECLARE_TR_FUNCTIONS(FilterTexts)

public:
    // The button after the "in subfolders" tick: "Filters", or "Filters (3)" with 3 set. The ▾
    // after it is painted.
    static QString button(int count);
    // Grey on a menu row whose column the pane does not show now.
    static QString notShown();
    static QString clearAll();
    // The tooltip and the accessible name of the ⌃⌄ button of the chips, and of ✕.
    static QString allFilters();
    static QString removeFilter(const QString &chip);

    // Options.
    static QString contains();
    static QString doesNotContain();
    static QString findInList();
    static QString all();
    static QString none();
    static QString ownRange();
    static QString clear();
    static QString sizeFrom();
    static QString sizeTo();
    static QString dateFrom();
    static QString dateTo();
    // A ready group: "under 100 KB", "yesterday".
    static QString sizeGroup(int group);
    static QString dateGroup(int group);
    static QString attribute(quint8 bit);
    static QString sizeUnit(core::SizeUnit unit);
    // The entry of a List for no value: items without an extension; the folder searched (its
    // name is shown when known).
    static QString noExtension();
    static QString listLabel(core::FileListColumn column, const QString &key, const QString &label,
                             const QString &startFolderName);

    // The value of a filter as the menu row and the chip show it: "over 1 MB", "pdf, docx",
    // "without “copy”". Empty when the filter is not set.
    static QString value(core::FileListColumn column, const core::ColumnFilter &filter, const QLocale &locale,
                         const QString &startFolderName = {});
    // A chip: "Size: over 1 MB".
    static QString chip(const QString &columnName, const QString &value);

private:
    static QString sizeText(qint64 bytes, const QLocale &locale);
    static QString boundText(const core::SizeBound &bound, const QLocale &locale);
    static QString sizeGroups(quint8 groups, const QLocale &locale);
};

} // namespace duo::app
