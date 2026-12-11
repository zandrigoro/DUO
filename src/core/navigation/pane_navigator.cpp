#include "duo/core/navigation/pane_navigator.h"

#include "duo/core/list/folder_refresh.h"
#include "duo/core/navigation/typed_path.h"
#include "duo/core/platform/path_case.h"
#include "duo/core/platform/platform_os.h"

#include <QDir>
#include <QFileInfo>

namespace duo::core {

namespace {

QString nfc(const QString &text)
{
    return text.normalized(QString::NormalizationForm_C);
}

QString joinPath(const QString &folder, const QString &name)
{
    return folder.endsWith(QLatin1Char('/')) ? folder + name : folder + QLatin1Char('/') + name;
}

QString displayPath(const Target &target)
{
    if (const auto *folder = target.as<FolderTarget>())
        return QDir::toNativeSeparators(folder->path);
    if (const auto *file = target.as<FileTarget>())
        return QDir::toNativeSeparators(file->path);
    if (const auto *search = target.as<SearchTarget>())
        return QDir::toNativeSeparators(search->rootPath);
    return {};
}

} // namespace

PaneNavigator::PaneNavigator(WindowLayoutState &state, PaneList &list, QString home)
    : m_state(state)
    , m_list(list)
    , m_home(home.isEmpty() ? QDir::homePath() : std::move(home))
{
}

QString PaneNavigator::currentFolder() const
{
    return activeFolderPath(m_state.pane(side()));
}

QString PaneNavigator::currentDisplayPath() const
{
    return QDir::toNativeSeparators(currentFolder());
}

QString PaneNavigator::folderPathOfRow(int row) const
{
    const FileListModel *model = m_list.model();
    if (row < 0 || row >= model->rowCount())
        return {};
    const FolderItem &item = model->itemAt(row);
    const QString folder = currentFolder();
    if (!item.isFolder || folder.isEmpty())
        return {};
    return joinPath(folder, item.relativePath());
}

bool PaneNavigator::openItem(int row)
{
    const QString path = folderPathOfRow(row);
    if (path.isEmpty())
        return false;
    m_state.navigateActiveTab(side(), FolderTarget{path});
    return true;
}

ItemsToOpen PaneNavigator::fileOfRow(int row) const
{
    ItemsToOpen items;
    const FileListModel *model = m_list.model();
    const QString folder = currentFolder();
    if (row >= 0 && row < model->rowCount() && !folder.isEmpty() && !model->itemAt(row).isFolder)
        items.files << joinPath(folder, model->itemAt(row).relativePath());
    return items;
}

ItemsToOpen PaneNavigator::selectedFiles() const
{
    const FileListModel *model = m_list.model();
    if (model->selection().items == 0)
        return fileOfRow(model->focusedRow());
    ItemsToOpen items;
    for (int row = 0; row < model->rowCount(); ++row) {
        if (!model->isRowSelected(row))
            continue;
        if (model->itemAt(row).isFolder)
            ++items.folders;
        else
            items.files << fileOfRow(row).files;
    }
    return items;
}

bool PaneNavigator::openItemInNewTab(int row, bool activate)
{
    return openFolderInNewTab(folderPathOfRow(row), activate);
}

void PaneNavigator::goBack()
{
    m_state.goBackInActiveTab(side());
}

void PaneNavigator::goForward()
{
    m_state.goForwardInActiveTab(side());
}

void PaneNavigator::goUp()
{
    const QString parent = parentFolder(currentFolder());
    if (!parent.isEmpty())
        m_state.navigateActiveTab(side(), FolderTarget{parent});
}

void PaneNavigator::goToHistoryEntry(int n)
{
    if (n >= 0)
        m_state.goBackInActiveTab(side(), n + 1);
}

bool PaneNavigator::canGoBack() const
{
    const Tab *tab = m_state.activeTab(side());
    return tab && tab->history().canGoBack();
}

bool PaneNavigator::canGoForward() const
{
    const Tab *tab = m_state.activeTab(side());
    return tab && tab->history().canGoForward();
}

bool PaneNavigator::canGoUp() const
{
    return !parentFolder(currentFolder()).isEmpty();
}

QStringList PaneNavigator::previousPlaces() const
{
    QStringList places;
    const Tab *tab = m_state.activeTab(side());
    if (!tab)
        return places;
    for (const Target &target : tab->history().backTargets())
        places << displayPath(target);
    return places;
}

QString PaneNavigator::parentFolder(const QString &path)
{
    return parentFolderPath(path);
}

QString PaneNavigator::diskCase(const QString &path)
{
    QStringList parts;
    QString root = path;
    for (;;) {
        const QFileInfo info(root);
        const QString parent = info.path();
        if (info.fileName().isEmpty() || parent == root || parent.isEmpty())
            break;
        parts.prepend(info.fileName());
        root = parent;
    }
    if (root.size() >= 2 && root[1] == QLatin1Char(':'))
        root[0] = root[0].toUpper();

    QString result = root;
    for (const QString &part : parts) {
        QString real = part;
        // A name filter treats * ? [ as wildcards: such a part keeps its case as typed.
        if (!part.contains(QLatin1Char('*')) && !part.contains(QLatin1Char('?'))
            && !part.contains(QLatin1Char('['))) {
            const QStringList entries = QDir(result).entryList(
                {part}, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
            for (const QString &entry : entries) {
                if (QString::compare(nfc(entry), nfc(part), Qt::CaseInsensitive) == 0) {
                    real = entry;
                    break;
                }
            }
        }
        result = joinPath(result, real);
    }
    return result;
}

TypedPathResult PaneNavigator::navigateToTypedPath(const QString &text)
{
    QString path = resolveTypedPath(text, currentFolder(), m_home);
    if (path.isEmpty())
        return TypedPathResult::NotFound;
    const QFileInfo info(path);
    if (!info.exists())
        return TypedPathResult::NotFound;
    if (platform::defaultPathCaseSensitivity(path) == Qt::CaseInsensitive)
        path = diskCase(path);

    if (info.isDir()) {
        m_state.navigateActiveTab(side(), FolderTarget{path});
        return TypedPathResult::Folder;
    }
    const QFileInfo file(path);
    m_state.navigateActiveTab(side(), FolderTarget{file.path()});
    m_list.focusItemNamed(file.fileName());
    return TypedPathResult::File;
}

QList<AddressSegment> PaneNavigator::segments() const
{
    return addressSegments(currentFolder(), platform::currentOs());
}

void PaneNavigator::openSegment(int index)
{
    const QList<AddressSegment> all = segments();
    if (index < 0 || index >= all.size() - 1)
        return; // out of range, or the current folder
    openFolder(all[index].path);
}

void PaneNavigator::openFolder(const QString &path)
{
    if (!path.isEmpty())
        m_state.navigateActiveTab(side(), FolderTarget{path});
}

void PaneNavigator::openRememberedFolder(const QString &path)
{
    m_list.setFollowVanishedOnNextMove(true);
    openFolder(path);
    m_list.setFollowVanishedOnNextMove(false);
}

bool PaneNavigator::openSegmentInNewTab(int index, bool activate)
{
    const QList<AddressSegment> all = segments();
    if (index < 0 || index >= all.size())
        return false;
    return openFolderInNewTab(all[index].path, activate);
}

bool PaneNavigator::openFolderInNewTab(const QString &path, bool activate)
{
    return !path.isEmpty() && m_state.openInNewTab(side(), FolderTarget{path}, activate);
}

std::unique_ptr<FolderDropDown> PaneNavigator::dropDownFor(int index, QObject *parent) const
{
    const QList<AddressSegment> all = segments();
    if (index < 0 || index >= all.size())
        return nullptr;
    auto dropDown = std::make_unique<FolderDropDown>(m_list.registry(), m_list.settings(), parent);
    // The marked folder: the next segment's name as on disk (the shown name is NFC).
    QString marked;
    if (index + 1 < all.size())
        marked = QFileInfo(all[index + 1].path).fileName();
    dropDown->open(all[index].path, marked);
    return dropDown;
}

} // namespace duo::core
