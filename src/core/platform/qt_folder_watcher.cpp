#include "duo/core/platform/folder_watcher.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHash>
#include <QList>
#include <QPointer>

namespace duo::core::platform {

namespace {

class QtFolderWatcher;

// One QFileSystemWatcher for all folder watchers of the application: on Linux each
// QFileSystemWatcher is an inotify instance, and a user may have only 128 of them by default;
// watches inside one instance are cheap. A path watched by several watchers is added once.
class WatchHub : public QObject
{
public:
    static WatchHub &instance()
    {
        static QPointer<WatchHub> hub;
        if (!hub)
            hub = new WatchHub(QCoreApplication::instance());
        return *hub;
    }

    // Returns false when the OS does not watch the path.
    bool add(const QString &path, QtFolderWatcher *watcher)
    {
        QList<QtFolderWatcher *> &users = m_users[path];
        if (users.isEmpty() && !m_watcher.directories().contains(path)
            && !m_watcher.addPath(path)) {
            m_users.remove(path);
            return false;
        }
        users.append(watcher);
        return true;
    }

    void remove(const QString &path, QtFolderWatcher *watcher)
    {
        auto it = m_users.find(path);
        if (it == m_users.end())
            return;
        it->removeAll(watcher);
        if (it->isEmpty()) {
            m_users.erase(it);
            m_watcher.removePath(path);
        }
    }

private:
    explicit WatchHub(QObject *parent);
    void onDirectoryChanged(const QString &path);

    QFileSystemWatcher m_watcher;
    QHash<QString, QList<QtFolderWatcher *>> m_users;
};

class QtFolderWatcher final : public FolderWatcher
{
public:
    explicit QtFolderWatcher(const QString &path)
        : m_path(QDir::cleanPath(path))
    {
        const QFileInfo info(m_path);
        if (!info.isDir() || !WatchHub::instance().add(m_path, this))
            return;
        m_watching = true;
        // The parent too: the folder's own removal or rename is reported there.
        if (!info.isRoot()) {
            m_parent = info.path();
            if (!WatchHub::instance().add(m_parent, this))
                m_parent.clear();
        }
    }

    ~QtFolderWatcher() override { stop(); }

    bool isWatching() const override { return m_watching; }

    // The hub reports a change of `path` (the folder or its parent).
    void onChanged(const QString &path)
    {
        if (!m_watching)
            return;
        if (!QFileInfo(m_path).isDir()) {
            stop(); // gone: nothing left to watch
            emit failed();
            return;
        }
        if (path == m_path)
            emit changed();
        // A change of the parent that left the folder in place is about other entries.
    }

private:
    void stop()
    {
        if (m_watching) {
            WatchHub::instance().remove(m_path, this);
            if (!m_parent.isEmpty())
                WatchHub::instance().remove(m_parent, this);
        }
        m_watching = false;
    }

    QString m_path;
    QString m_parent;
    bool m_watching = false;
};

WatchHub::WatchHub(QObject *parent)
    : QObject(parent)
{
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this,
            &WatchHub::onDirectoryChanged);
}

void WatchHub::onDirectoryChanged(const QString &path)
{
    // A copy: a watcher may stop (and leave the list) while it is told.
    const QList<QtFolderWatcher *> users = m_users.value(path);
    for (QtFolderWatcher *watcher : users) {
        if (m_users.value(path).contains(watcher))
            watcher->onChanged(path);
    }
}

} // namespace

std::unique_ptr<FolderWatcher> createFolderWatcher(const QString &path)
{
    return std::make_unique<QtFolderWatcher>(path);
}

} // namespace duo::core::platform
