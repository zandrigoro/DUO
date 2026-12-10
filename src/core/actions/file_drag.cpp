#include "duo/core/actions/file_drag.h"

#include "duo/core/targets/target_comparer.h"

#include <QDir>

#include <algorithm>
#include <utility>

namespace duo::core {

FileDrag::FileDrag(std::shared_ptr<platform::TransferFileSystem> fs, TransferQueue &queue)
    : m_fs(std::move(fs))
    , m_queue(queue)
{
}

bool FileDrag::enter(const QMimeData &data)
{
    leave();
    m_files = platform::readClipboardFiles(data);
    if (m_files.isEmpty())
        return false;
    m_sourceFolders = platform::foldersOf(m_files);
    return true;
}

void FileDrag::leave()
{
    m_files = {};
    m_sourceFolders.clear();
    m_objects.reset();
    m_known.clear();
}

const FileDrag::Folder &FileDrag::look(const QString &folder)
{
    auto known = m_known.find(folder);
    if (known == m_known.end())
        known = m_known.insert(folder, {m_fs->realPath(folder), m_fs->volumeId(folder)});
    return *known;
}

const PathSet &FileDrag::objects()
{
    if (!m_objects) {
        m_objects = m_sourceFolders.size() == 1
                        ? PathSet::ofFolder(look(m_sourceFolders.first()).real, m_files.paths)
                        : PathSet(m_files.paths, [this](const QString &folder) { return m_fs->realPath(folder); });
    }
    return *m_objects;
}

bool FileDrag::isDragged(const QString &folder, const QString &name)
{
    // The folder resolved, the object not: a link is itself, not what it leads to.
    return !m_files.isEmpty() && objects().holds(QDir(look(folder).real).filePath(name));
}

DropEffect FileDrag::effectAt(const QString &folder, const DropWish &wish)
{
    if (m_files.isEmpty() || folder.isEmpty())
        return DropEffect::None;
    const Folder target = look(folder);
    if (objects().holds(target.real))
        return DropEffect::None; // into itself
    // As Explorer does, the first object speaks for all of them. An unknown disk is another one.
    const Folder source = look(m_sourceFolders.first());
    const bool sameDisk = !target.volume.isEmpty() && source.volume == target.volume;

    DropEffect effect = DropEffect::None;
    if (wish.forceCopy)
        effect = wish.mayCopy ? DropEffect::Copy : DropEffect::None;
    else if (wish.mayMove && (wish.forceMove || sameDisk || !wish.mayCopy))
        effect = DropEffect::Move;
    else if (wish.mayCopy)
        effect = DropEffect::Copy;

    if (effect == DropEffect::Move
        && std::all_of(m_sourceFolders.cbegin(), m_sourceFolders.cend(), [&](const QString &from) {
               return TargetComparer::standard().pathsEqual(look(from).real, target.real);
           }))
        return DropEffect::None;
    return effect;
}

PasteResult FileDrag::drop(const QString &folder, DropEffect effect)
{
    platform::ClipboardFiles files = std::exchange(m_files, {});
    leave();
    if (effect == DropEffect::None)
        return {};
    files.cut = effect == DropEffect::Move;
    return placeFiles(m_queue, files, folder, false);
}

} // namespace duo::core
