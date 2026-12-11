#pragma once

#include "duo/core/list/pane_list.h"
#include "duo/core/platform/clipboard_files.h"

#include <QList>
#include <QMimeData>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QStringList>

#include <memory>
#include <optional>

namespace duo::core {

class TransferQueue;

// The clipboard of the system. Qt's one is in Qt Gui, so the app gives it to Core.
class SystemClipboard
{
public:
    virtual ~SystemClipboard() = default;
    virtual const QMimeData *data() const = 0; // nullptr: nothing
    virtual void setData(std::unique_ptr<QMimeData> data) = 0;
    virtual void clear() = 0;
};

// "Копіювати як…"
enum class CopyAs {
    Name,
    FullPath,
    QuotedPath, // for a command line
};
// One object per line, with native separators.
QString copyAsText(CopyAs as, const QStringList &paths);

// What Ctrl+V did.
struct PasteResult
{
    enum class State {
        NoFolder,      // there is no folder to paste into
        NoFiles,       // the clipboard has no files
        SameFolder,    // a cut: all of them are in this folder already
        AskName,       // a copy of `source` into its own folder: under which name?
        AlreadyQueued, // the same task waits or runs
        Started,
        Reading,       // a long list of another program is read on another thread: FileClipboard::pasted() follows
    };
    State state = State::NoFiles;
    bool cut = false;
    QString source;
};

// `names` of `folder`, for the clipboard or a drag. `folders`: see FileClipboard::putFiles().
platform::ClipboardFiles filesOfFolder(const QString &folder, const QStringList &names,
                                       std::optional<qint64> folders = {});

// Puts `files` into `folder` with the transfer queue: a move when they are cut, otherwise a copy; what
// is in `folder` already is copied next to itself. `askName`: a single copy of that kind is not
// started, its name is asked for (AskName); otherwise it gets a number. For a paste and a drop.
PasteResult placeFiles(TransferQueue &queue, const platform::ClipboardFiles &files, const QString &folder,
                       bool askName);

// Copy, cut and paste of files (task 026), between the panes and with other programs. A paste is an
// ordinary task of the transfer queue.
//
// A cut moves nothing: the files are only marked (FileListModel::isRowCut) in every pane that shows
// their folder, until they are pasted, the clipboard gets something else, or cancelCut().
class FileClipboard : public QObject
{
    Q_OBJECT

public:
    // Both must outlive this object.
    FileClipboard(SystemClipboard &clipboard, TransferQueue &queue, QObject *parent = nullptr);

    // A pane that shows the marks.
    void addPane(PaneList *list);

    // Puts `names` of `folder` on the clipboard. False: the clipboard did not take them.
    // `folders`: how many of them are folders, when the caller knows it; then a paste need not look.
    bool putFiles(const QString &folder, const QStringList &names, bool cut,
                  std::optional<qint64> folders = {});
    bool putText(const QString &text);

    bool hasFiles() const;
    // Ctrl+V. A long list of another program (Windows) is read on another thread, not on the window's
    // (task 033): then the state is Reading, and pasted() gives the result.
    PasteResult paste(const QString &folder);

    // Esc in a pane that shows `folder`: the files cut there stay, also after Ctrl+V.
    void cancelCut(const QString &folder);

    // The system says that the clipboard has changed.
    void followClipboard();

    // From this size on (bytes, about 1,000 names) the list of another program is read aside.
    static constexpr qsizetype kReadAsideBytes = 64 * 1024;

signals:
    void pasted(const duo::core::PasteResult &result); // after Reading

private:
    PasteResult finishPaste(const PasteResult &result, const QMimeData *data);
    platform::ClipboardFiles files() const;
    bool holds(const platform::ClipboardFiles &expected) const;
    void setCut(const platform::ClipboardFiles &files);
    void markIn(PaneList &list) const;

    SystemClipboard &m_clipboard;
    TransferQueue &m_queue;
    QList<QPointer<PaneList>> m_panes;
    platform::ClipboardFiles m_cut; // by DUO, not pasted yet
    QString m_cutFolder;
    QSet<QString> m_cutNames;
};

} // namespace duo::core
