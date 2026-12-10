#include "duo/core/actions/file_clipboard.h"

#include "duo/core/platform/path_case.h"
#include "duo/core/transfers/transfer_queue.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>

#include <algorithm>

namespace duo::core {

using platform::ClipboardFiles;

QString copyAsText(CopyAs as, const QStringList &paths)
{
    QStringList lines;
    for (const QString &path : paths) {
        const QString native = QDir::toNativeSeparators(path);
        switch (as) {
        case CopyAs::Name:
            lines << QFileInfo(path).fileName();
            break;
        case CopyAs::FullPath:
            lines << native;
            break;
        case CopyAs::QuotedPath:
            lines << platform::quotedPath(native);
            break;
        }
    }
    return lines.join(QLatin1Char('\n'));
}

FileClipboard::FileClipboard(SystemClipboard &clipboard, TransferQueue &queue, QObject *parent)
    : QObject(parent)
    , m_clipboard(clipboard)
    , m_queue(queue)
{
}

void FileClipboard::addPane(PaneList *list)
{
    m_panes.append(list);
    connect(list, &PaneList::statusChanged, this, [this, list] { markIn(*list); });
    markIn(*list);
}

ClipboardFiles FileClipboard::files() const
{
    const QMimeData *data = m_clipboard.data();
    return data ? platform::readClipboardFiles(*data) : ClipboardFiles();
}

bool FileClipboard::hasFiles() const
{
    return !files().isEmpty();
}

bool FileClipboard::holds(const ClipboardFiles &expected) const
{
    const ClipboardFiles now = files();
    // In one Unicode form: macOS may give a name back in the other one.
    return now.cut == expected.cut
           && std::equal(now.paths.cbegin(), now.paths.cend(), expected.paths.cbegin(), expected.paths.cend(),
                         [](const QString &a, const QString &b) {
                             return a == b
                                    || a.normalized(QString::NormalizationForm_C)
                                           == b.normalized(QString::NormalizationForm_C);
                         });
}

bool FileClipboard::putFiles(const QString &folder, const QStringList &names, bool cut,
                             std::optional<qint64> folders)
{
    ClipboardFiles files;
    files.cut = cut;
    files.folders = folders;
    for (const QString &name : names)
        files.paths << QDir::cleanPath(QDir(folder).filePath(name));
    if (files.isEmpty())
        return false;
    m_clipboard.setData(platform::makeClipboardFiles(files));
    const bool done = holds(files);
    if (done)
        setCut(cut ? files : ClipboardFiles());
    else
        followClipboard();
    return done;
}

bool FileClipboard::putText(const QString &text)
{
    auto data = std::make_unique<QMimeData>();
    data->setText(text);
    m_clipboard.setData(std::move(data));
    followClipboard();
    const QMimeData *now = m_clipboard.data();
    return now && now->text() == text;
}

PasteResult FileClipboard::paste(const QString &folder)
{
    using State = PasteResult::State;
    PasteResult result;
    const auto with = [&result](State state) {
        result.state = state;
        return result;
    };
    if (folder.isEmpty())
        return with(State::NoFolder);
    const ClipboardFiles pasted = files();
    if (pasted.isEmpty())
        return with(State::NoFiles);
    result.cut = pasted.cut;
    // Another program may have taken them from several folders: each folder is compared once.
    const auto isElsewhere = [&folder](const QString &from) {
        return paneTransfer(TransferKind::Copy, from, folder, 1) == PaneTransfer::ToFolder;
    };
    QStringList here;
    QStringList elsewhere;
    if (pasted.folders) {
        (isElsewhere(QFileInfo(pasted.paths.first()).absolutePath()) ? elsewhere : here) = pasted.paths;
    } else {
        QHash<QString, bool> known;
        QStringView last;
        bool other = false;
        for (const QString &path : pasted.paths) {
            const QStringView from = QStringView(path).first(path.lastIndexOf(QLatin1Char('/')) + 1); // a clean path
            if (from != last) {
                last = from;
                const QString name = from.toString();
                const auto found = known.constFind(name);
                other = found != known.constEnd() ? *found : *known.insert(name, isElsewhere(name));
            }
            (other ? elsewhere : here) << path;
        }
    }
    if (pasted.cut) {
        if (elsewhere.isEmpty())
            return with(State::SameFolder);
        // All of them: the result says that some were here already.
        if (m_queue.add(TransferKind::Move, pasted.paths, folder, pasted.folders) == 0)
            return with(State::AlreadyQueued);
        m_clipboard.clear(); // as Explorer does: they are not there for a second paste
        setCut({});
        return with(State::Started);
    }
    if (elsewhere.isEmpty() && here.size() == 1) {
        result.source = here.first();
        return with(State::AskName);
    }
    bool started = false;
    if (!elsewhere.isEmpty())
        started = m_queue.add(TransferKind::Copy, elsewhere, folder, pasted.folders) != 0;
    if (!here.isEmpty())
        started = m_queue.addCopyBeside(here, {}, pasted.folders) != 0 || started;
    return with(started ? State::Started : State::AlreadyQueued);
}

void FileClipboard::cancelCut(const QString &folder)
{
    if (m_cut.isEmpty() || paneTransfer(TransferKind::Move, m_cutFolder, folder, 1) != PaneTransfer::SameFolder)
        return;
    if (holds(m_cut))
        m_clipboard.clear();
    setCut({});
}

void FileClipboard::followClipboard()
{
    // The clipboard of other programs is read only while files cut here wait for their paste.
    if (!m_cut.isEmpty() && !holds(m_cut))
        setCut({});
}

void FileClipboard::setCut(const ClipboardFiles &files)
{
    m_cut = files;
    m_cutFolder = files.isEmpty() ? QString() : QFileInfo(files.paths.first()).absolutePath();
    m_cutNames.clear();
    for (const QString &path : files.paths)
        m_cutNames.insert(QFileInfo(path).fileName());
    for (const QPointer<PaneList> &list : std::as_const(m_panes)) {
        if (list)
            markIn(*list);
    }
}

void FileClipboard::markIn(PaneList &list) const
{
    const bool shown = !m_cut.isEmpty()
                       && paneTransfer(TransferKind::Move, m_cutFolder, list.folderPath(), 1)
                              == PaneTransfer::SameFolder;
    list.model()->setCutNames(shown ? m_cutNames : QSet<QString>());
}

} // namespace duo::core
