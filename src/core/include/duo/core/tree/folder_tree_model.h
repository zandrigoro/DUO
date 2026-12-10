#pragma once

#include "duo/core/targets/path_set.h"
#include "duo/core/folders/folder_read_result.h"
#include "duo/core/folders/folder_source.h"
#include "duo/core/folders/folder_source_registry.h"
#include "duo/core/platform/folder_watcher.h"
#include "duo/core/tree/folder_tree_roots.h"

#include <QAbstractItemModel>
#include <QFutureWatcher>
#include <QList>
#include <QLocale>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace duo::core {

// One read of a tree node (made on a worker thread): its subfolders in list order.
struct TreeRead
{
    struct Child
    {
        QString name;
        bool isHidden = false;
        bool isLink = false;
    };
    bool readable = false;
    // A link that leads back to one of its own ancestors: not followed.
    bool loop = false;
    // The real location of the node (links resolved); empty when unknown.
    QString realPath;
    QList<Child> children;
};

// The folder tree of one pane: roots (see folderTreeRoots) and their subfolders.
// Folders only, read lazily: a node is read when it is expanded (or when following a path
// needs it), on a worker thread. While a node is read for the first time it has one child,
// the "reading" placeholder. A node shows an expand arrow until a read shows it has no
// subfolders; an unreadable folder simply has none. Children are sorted like folders in the
// list (natural order, collation of the locale). Hidden folders are kept and filtered by
// setShowHidden(). Links (symbolic links, junctions) are marked (IsLinkRole); a link that
// leads back to one of its own ancestors is never followed (no loops).
//
// Expanding a collapsed node reads it again; children that are still there keep their own
// expanded branches.
//
// Watching (task 015): the expanded nodes that are shown (all their ancestors expanded) are
// watched (platform::FolderWatcher), the first kMaxWatches of them in tree order; the others
// are read again when expanded again. A hint re-reads the node kCoalesceMs later (one re-read
// for any number of hints in that time; a node that is being read is read once more after
// it). A re-read is merged by difference: rows are removed and inserted, nodes that stay keep
// their expanded branches, the selection stays on its node, the view keeps its scrolling.
//
// Following the current folder (followPath) reads the levels it needs, then expands the path
// to the folder, selects it and asks the view to scroll it into view; other branches stay
// as they are. When the folder cannot be reached (missing, hidden while hidden folders are
// not shown), nothing visible changes.
class FolderTreeModel : public QAbstractItemModel
{
    Q_OBJECT

public:
    enum class NodeKind {
        Home,
        Desktop,
        Documents,
        Downloads,
        Volume,
        Folder,
        Placeholder, // "reading..." while a node is read for the first time
    };

    enum Role {
        PathRole = Qt::UserRole + 1, // QString; empty for the placeholder
        NodeKindRole,                // int (NodeKind)
        IsLinkRole,                  // bool
        IsHiddenRole,                // bool
        OnCurrentPathRole,           // bool: on the path from the root to the current folder
        IsPlaceholderRole,           // bool
    };

    // Words Core must not hard-code (translated in the app).
    struct Texts
    {
        QString home;
        QString desktop;
        QString documents;
        QString downloads;
        QString reading; // the placeholder
    };

    static constexpr int kMaxWatches = 64;
    static constexpr int kCoalesceMs = 300;

    explicit FolderTreeModel(const FolderSourceRegistry &registry, QObject *parent = nullptr);
    ~FolderTreeModel() override;

    void setTexts(Texts texts);
    // The alphabet for sorting names (default: the system locale). Used by the next reads.
    void setCollationLocale(const QLocale &locale) { m_collationLocale = locale; }

    // Replaces all nodes (resets the model; reads are canceled). Waiting walks (expandPath,
    // followPath) stay and continue on the new roots.
    void setRoots(const QList<TreeRoot> &roots);
    bool hasRoots() const { return !m_roots.empty(); }

    bool showHidden() const { return m_showHidden; }
    // Filters the loaded nodes again (no new reads).
    void setShowHidden(bool show);

    // Expanding a collapsed node reads it (again); an expanded node is left as it is.
    // expandedChanged() tells the view; expandedPathsChanged() tells the state.
    void expand(const QModelIndex &index);
    void collapse(const QModelIndex &index);
    bool isExpanded(const QModelIndex &index) const;
    bool isReading(const QModelIndex &index) const;
    // The paths of all expanded nodes (also under collapsed parents), in tree order.
    QStringList expandedPaths() const;

    // Expands the folder at `path` and the path to it (reading the levels it needs).
    void expandPath(const QString &path);
    // Follows the current folder (see the class comment). Replaces a follow still waiting.
    void followPath(const QString &path);
    // The folder last followed successfully (the "current path" marks lead to it).
    QString currentPath() const { return m_currentPath; }

    // The selected node (the view's current item): a user move (no navigation) or a follow.
    QModelIndex selectedIndex() const;
    QString selectedPath() const;
    void select(const QModelIndex &index);

    // The node shown for `path` (only nodes that exist now; the root with the longest
    // matching path is used); invalid when there is none.
    QModelIndex indexForPath(const QString &path) const;

    // DUO renamed the folder `from` to `to` (task 022): its node and those inside keep their
    // branches and the selection under the new path; a re-read of the parent puts it in order.
    void renameFolder(const QString &from, const QString &to);
    // Folders that are being renamed or deleted: nodes at or inside them are not watched (on
    // Windows an open watch stands in the way); afterwards they are watched and read again.
    void setHeldFolders(const PathSet &paths);

    // No read running and no walk waiting.
    bool isIdle() const { return m_reads.empty() && m_walks.empty(); }
    // Number of reads started so far (tests).
    int readsStarted() const { return m_readsStarted; }

    // How folders are watched (default: platform::createFolderWatcher). For tests.
    void setWatcherFactory(platform::FolderWatcherFactory factory);
    // The watched folders, in tree order (tests).
    QStringList watchedPaths() const;

    QModelIndex index(int row, int column, const QModelIndex &parent = {}) const override;
    QModelIndex parent(const QModelIndex &child) const override;
    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    bool hasChildren(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

signals:
    // Core expanded or collapsed a node; the view follows.
    void expandedChanged(const QModelIndex &index, bool expanded);
    // The set of expanded nodes changed (for the pane's stored state).
    void expandedPathsChanged();
    // Core changed the selected node (a follow or select()).
    void selectionChanged();
    // The view should scroll this node into view.
    void revealRequested(const QModelIndex &index);
    // A read of `path` finished and its children are in the model.
    void readFinished(const QString &path);

private:
    struct Node;
    struct Walk
    {
        QString path;
        bool expandLast = false;
        bool follow = false;
    };

    Node *nodeOf(const QModelIndex &index) const;
    QModelIndex indexOf(const Node *node) const;
    const std::vector<Node *> &rowsOf(const Node *node) const;

    void startRead(Node *node);
    void onReadFinished(Node *node);
    void applyRead(Node *node, TreeRead read);
    // Replaces the shown children of `node` with `shown` (a subsequence of the same order),
    // with row removals and insertions the view can follow.
    void setShownChildren(Node *node, std::vector<Node *> shown);
    void refilter(Node *node);
    std::vector<Node *> filtered(const Node *node) const;
    // Cancels the reads of `node` and its descendants and forgets pointers to them.
    void forgetSubtree(Node *node);
    void setExpandedFlag(Node *node, bool expanded, bool reread);
    // Watches the shown expanded nodes (see the class comment) and no others.
    void updateWatches();
    void onWatchHint(Node *node);
    bool isHeld(const Node *node) const;
    void rereadHinted();

    void runWalks();
    // Returns true when the walk is finished (done or not possible).
    bool runWalk(const Walk &walk);
    Node *bestRoot(const QString &normalizedPath) const;
    Node *findShownChild(const Node *node, const QString &name) const;
    void setCurrent(Node *root, const QString &path);
    void emitCurrentPathChanged(Node *root, const QString &path);
    bool isOnCurrentPath(const Node *node) const;

    const FolderSourceRegistry &m_registry;
    Texts m_texts;
    QLocale m_collationLocale = QLocale::system();
    bool m_showHidden = false;
    std::vector<std::unique_ptr<Node>> m_roots;
    std::vector<Node *> m_rootRows;

    struct PendingRead
    {
        std::unique_ptr<FolderSource> source;
        QFuture<TreeRead> future;
        std::unique_ptr<QFutureWatcher<TreeRead>> watcher;
    };
    std::unordered_map<Node *, PendingRead> m_reads;
    int m_readsStarted = 0;

    platform::FolderWatcherFactory m_watcherFactory;
    std::unordered_map<Node *, std::unique_ptr<platform::FolderWatcher>> m_watches;
    std::unordered_set<Node *> m_brokenWatches; // failed: watched anew after the next read
    std::unordered_set<Node *> m_hinted;        // to be read again
    QTimer m_hintTimer;
    PathSet m_heldFolders;

    std::vector<Walk> m_walks;
    bool m_runningWalks = false;

    Node *m_selected = nullptr;
    Node *m_currentRoot = nullptr;
    QString m_currentPath;           // as given
    QString m_currentPathNormalized; // for comparisons
};

} // namespace duo::core
