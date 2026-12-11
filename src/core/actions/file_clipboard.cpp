#include "duo/core/actions/file_clipboard.h"

#include "duo/core/platform/path_case.h"
#include "duo/core/transfers/transfer_queue.h"

#include <QDir>
#include <QFileInfo>
#include <QFuture>
#include <QHash>
#include <QPromise>
#include <QThreadPool>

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

ClipboardFiles filesOfFolder(const QString &folder, const QStringList &names, std::optional<qint64> folders)
{
    ClipboardFiles files;
    files.folders = folders;
    files.paths.reserve(names.size());
    for (const QString &name : names)
        files.paths << QDir::cleanPath(QDir(folder).filePath(name));
    return files;
}

PasteResult placeFiles(TransferQueue &queue, const ClipboardFiles &pasted, const QString &folder, bool askName)
{
    using State = PasteResult::State;
    PasteResult result;
    const auto with = [&result](State state) {
        result.state = state;
        return result;
    };
    if (folder.isEmpty())
        return with(State::NoFolder);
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
        const auto isElsewhereOf = [&](const QString &path) {
            const QString from = path.first(path.lastIndexOf(QLatin1Char('/')) + 1); // a clean path
            const auto found = known.constFind(from);
            return found != known.constEnd() ? *found : *known.insert(from, isElsewhere(from));
        };
        // The folder changes seldom: it is looked up only when it does.
        const auto sameFolder = [](const QString &a, const QString &b) {
            const qsizetype slash = a.lastIndexOf(QLatin1Char('/'));
            return slash == b.lastIndexOf(QLatin1Char('/'))
                   && QStringView(a).first(slash) == QStringView(b).first(slash);
        };
        const bool first = isElsewhereOf(pasted.paths.first());
        bool oneSide = true;
        for (qsizetype i = 1; i < pasted.paths.size() && oneSide; ++i) {
            if (!sameFolder(pasted.paths.at(i), pasted.paths.at(i - 1)))
                oneSide = isElsewhereOf(pasted.paths.at(i)) == first;
        }
        if (oneSide) { // the list is shared, not copied path by path (task 031)
            (first ? elsewhere : here) = pasted.paths;
        } else {
            bool side = first;
            for (qsizetype i = 0; i < pasted.paths.size(); ++i) {
                const QString &path = pasted.paths.at(i);
                if (i > 0 && !sameFolder(path, pasted.paths.at(i - 1)))
                    side = isElsewhereOf(path);
                (side ? elsewhere : here) << path;
            }
        }
    }
    if (pasted.cut) {
        if (elsewhere.isEmpty())
            return with(State::SameFolder);
        // All of them: the result says that some were here already.
        if (queue.add(TransferKind::Move, pasted.paths, folder, pasted.folders) == 0)
            return with(State::AlreadyQueued);
        return with(State::Started);
    }
    if (askName && elsewhere.isEmpty() && here.size() == 1) {
        result.source = here.first();
        return with(State::AskName);
    }
    bool started = false;
    if (!elsewhere.isEmpty())
        started = queue.add(TransferKind::Copy, elsewhere, folder, pasted.folders) != 0;
    if (!here.isEmpty())
        started = queue.addCopyBeside(here, {}, pasted.folders) != 0 || started;
    return with(started ? State::Started : State::AlreadyQueued);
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
    ClipboardFiles files = filesOfFolder(folder, names, folders);
    files.cut = cut;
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
    const QMimeData *data = folder.isEmpty() ? nullptr : m_clipboard.data();
    std::optional<platform::ClipboardBytes> bytes = data ? platform::clipboardBytes(*data) : std::nullopt;
    if (!bytes || bytes->windowsList.size() < kReadAsideBytes)
        return finishPaste(placeFiles(m_queue, data ? files() : ClipboardFiles(), folder, true), data);

    // 100,000 names take ~50 ms to read; the window goes on meanwhile. The queue is the window's thread's.
    PasteResult reading;
    reading.state = PasteResult::State::Reading;
    reading.cut = bytes->cut;
    auto promise = std::make_shared<QPromise<ClipboardFiles>>();
    QFuture<ClipboardFiles> future = promise->future();
    promise->start();
    QThreadPool::globalInstance()->start([promise, read = std::move(*bytes)] {
        promise->addResult(platform::readClipboardBytes(read));
        promise->finish();
    });
    future.then(this, [this, folder, data](const ClipboardFiles &files) {
        emit pasted(finishPaste(placeFiles(m_queue, files, folder, true), data));
    });
    return reading;
}

PasteResult FileClipboard::finishPaste(const PasteResult &result, const QMimeData *data)
{
    // As Explorer does: they are not there for a second paste. Unless the clipboard got something else
    // while they were read.
    if (result.cut && result.state == PasteResult::State::Started && m_clipboard.data() == data) {
        m_clipboard.clear();
        setCut({});
    }
    return result;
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
