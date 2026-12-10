#pragma once

#include "duo/core/actions/file_clipboard.h"
#include "duo/core/platform/clipboard_files.h"
#include "duo/core/platform/transfer_file_system.h"
#include "duo/core/targets/path_set.h"

#include <QHash>
#include <QMimeData>
#include <QString>
#include <QStringList>

#include <memory>
#include <optional>

namespace duo::core {

class TransferQueue;

enum class DropEffect {
    None, // not allowed here
    Copy,
    Move,
};

// What the user and the program the files come from have to say about the effect.
struct DropWish
{
    bool forceCopy = false; // Ctrl is held
    bool forceMove = false; // Shift is held
    bool mayCopy = true;    // the program of the files offers it
    bool mayMove = true;
};

// Files dragged over DUO, from a pane or from another program (task 031): what a drop would do, and
// the drop itself, an ordinary task of the transfer queue.
//
// The same disk moves, another disk copies; Ctrl forces a copy (also with Shift: the safe one), Shift
// a move. Refused: a folder into itself or a folder inside it, and a move into the folder the files
// are in. A copy there is made next to the originals with a number, without a question.
class FileDrag
{
public:
    // `queue` must outlive this object; `fs` is the queue's.
    FileDrag(std::shared_ptr<platform::TransferFileSystem> fs, TransferQueue &queue);

    // The drag comes over DUO, and it leaves or ends. False: no files in it.
    bool enter(const QMimeData &data);
    void leave();

    // `name` in `folder` is one of the dragged objects.
    bool isDragged(const QString &folder, const QString &name);
    // Asked for every move of the mouse: the disk is read once for each folder.
    DropEffect effectAt(const QString &folder, const DropWish &wish);

    // Drops the files into `folder`; the drag is over then.
    PasteResult drop(const QString &folder, DropEffect effect);

private:
    struct Folder
    {
        QString real;
        QString volume;
    };
    const Folder &look(const QString &folder);
    const PathSet &objects();

    std::shared_ptr<platform::TransferFileSystem> m_fs;
    TransferQueue &m_queue;
    platform::ClipboardFiles m_files;
    QStringList m_sourceFolders; // each once
    std::optional<PathSet> m_objects; // under their real folders; made when first needed
    QHash<QString, Folder> m_known;
};

} // namespace duo::core
