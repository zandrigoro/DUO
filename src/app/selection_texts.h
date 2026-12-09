#pragma once

#include <QCoreApplication>
#include <QString>

#include "duo/core/list/file_list_model.h"

namespace duo::app {

// The pane status line while something is selected (task 023).
class SelectionTexts
{
    Q_DECLARE_TR_FUNCTIONS(duo::app::SelectionTexts)

public:
    // "Вибрано 12 з 340 · 48,2 МБ"; without the size when only folders are selected.
    static QString status(const core::FileListModel::Selection &selection, int rows);
    // "Розмір папок не враховано" when there is a folder among them, else empty.
    static QString toolTip(const core::FileListModel::Selection &selection);
};

} // namespace duo::app
