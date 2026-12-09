#include "selection_texts.h"

#include "transfer_texts.h"

namespace duo::app {

QString SelectionTexts::status(const core::FileListModel::Selection &selection, int rows)
{
    const QString count = tr("Selected %1 of %2").arg(selection.items).arg(rows);
    if (selection.folders == selection.items)
        return count;
    return count + QStringLiteral(" · ") + TransferTexts::size(selection.bytes);
}

QString SelectionTexts::toolTip(const core::FileListModel::Selection &selection)
{
    return selection.folders > 0 ? tr("The size of folders is not counted") : QString();
}

} // namespace duo::app
