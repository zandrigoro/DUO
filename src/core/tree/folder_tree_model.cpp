#include "duo/core/tree/folder_tree_model.h"

#include "duo/core/list/file_list_model.h"
#include "duo/core/platform/path_case.h"
#include "duo/core/targets/target_comparer.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QThreadPool>

#include <algorithm>
#include <functional>
#include <unordered_set>
#include <utility>

namespace duo::core {

struct FolderTreeModel::Node
{
    Node *parent = nullptr;
    Node *root = nullptr;
    NodeKind kind = NodeKind::Folder;
    QString name;  // as on disk (folders)
    QString key;   // the name in NFC, case folded where the disk ignores case
    QString label; // volumes
    QString path;  // the path in the tree (through links)
    QString norm;  // `path` in the form paths are compared in
    bool hidden = false;
    bool link = false;
    bool readOnce = false;
    bool reading = false;
    bool expanded = false;
    int row = 0;
    std::vector<std::unique_ptr<Node>> all; // every subfolder, in list order
    std::vector<Node *> shown;              // the rows: `all` without filtered hidden ones
    std::unique_ptr<Node> placeholder;
    std::vector<Node *> placeholderRows;
};

namespace {

using NodeKind = FolderTreeModel::NodeKind;

Qt::CaseSensitivity caseFor(const QString &path)
{
    return platform::defaultPathCaseSensitivity(path);
}

QString nameKey(const QString &name, Qt::CaseSensitivity cs)
{
    const QString nfc = name.normalized(QString::NormalizationForm_C);
    return cs == Qt::CaseInsensitive ? nfc.toCaseFolded() : nfc;
}

QString joinPath(const QString &parent, const QString &name)
{
    if (parent.endsWith(QLatin1Char('/')))
        return parent + name;
    return parent + QLatin1Char('/') + name;
}

// True when `path` is `ancestor` or inside it (both normalized).
bool isSameOrInside(const QString &path, const QString &ancestor, Qt::CaseSensitivity cs)
{
    if (path.compare(ancestor, cs) == 0)
        return true;
    const QString prefix =
        ancestor.endsWith(QLatin1Char('/')) ? ancestor : ancestor + QLatin1Char('/');
    return path.startsWith(prefix, cs);
}

NodeKind kindOf(TreeRootKind kind)
{
    switch (kind) {
    case TreeRootKind::Home:
        return NodeKind::Home;
    case TreeRootKind::Desktop:
        return NodeKind::Desktop;
    case TreeRootKind::Documents:
        return NodeKind::Documents;
    case TreeRootKind::Downloads:
        return NodeKind::Downloads;
    case TreeRootKind::Volume:
        break;
    }
    return NodeKind::Volume;
}

// Runs on a worker thread.
TreeRead prepareTreeRead(const FolderReadResult &result, const QString &path, bool isLink,
                         const QStringList &ancestorPaths, const QLocale &locale)
{
    TreeRead read;
    if (isLink) {
        const QString real = QFileInfo(path).canonicalFilePath();
        if (real.isEmpty())
            return read; // a broken link
        read.realPath = QDir::cleanPath(real);
        const QString target = TargetComparer::standard().normalizedPath(read.realPath);
        const Qt::CaseSensitivity cs = caseFor(target);
        for (const QString &ancestorPath : ancestorPaths) {
            // The ancestors are compared by their canonical paths too: a link in the path
            // above them (macOS /var -> /private/var, a linked home, a tree root reached
            // through a link) would otherwise hide the loop (task 012-fix-2).
            const QString canonical = QFileInfo(ancestorPath).canonicalFilePath();
            const QString ancestor = TargetComparer::standard().normalizedPath(
                canonical.isEmpty() ? ancestorPath : QDir::cleanPath(canonical));
            // The link leads to an ancestor, or to a folder that contains one: following it
            // would come back here.
            if (isSameOrInside(ancestor, target, cs)) {
                read.loop = true;
                return read;
            }
        }
    }
    if (!result.isAvailable())
        return read;
    read.readable = true;

    QList<FolderItem> folders;
    for (const FolderItem &item : result.itemList()) {
        if (item.isFolder)
            folders.append(item);
    }
    const PreparedListing prepared = prepareListing(std::move(folders), locale);
    std::vector<int> order(static_cast<std::size_t>(prepared.items.size()));
    for (std::size_t i = 0; i < order.size(); ++i)
        order[static_cast<std::size_t>(prepared.nameRank[i])] = static_cast<int>(i);
    read.children.reserve(prepared.items.size());
    for (const int i : order) {
        const FolderItem &item = prepared.items[i];
        read.children.append(TreeRead::Child{item.name, item.isHidden, item.isSymbolicLink});
    }
    return read;
}

} // namespace

FolderTreeModel::FolderTreeModel(const FolderSourceRegistry &registry, QObject *parent)
    : QAbstractItemModel(parent), m_registry(registry), m_watcherFactory(platform::createFolderWatcher)
{
    m_hintTimer.setSingleShot(true);
    m_hintTimer.setInterval(kCoalesceMs);
    connect(&m_hintTimer, &QTimer::timeout, this, &FolderTreeModel::rereadHinted);
}

FolderTreeModel::~FolderTreeModel()
{
    for (auto &[node, read] : m_reads)
        read.future.cancel();
}

void FolderTreeModel::setTexts(Texts texts)
{
    m_texts = std::move(texts);
    if (!m_rootRows.empty())
        emit dataChanged(index(0, 0), index(static_cast<int>(m_rootRows.size()) - 1, 0),
                         {Qt::DisplayRole});
}

FolderTreeModel::Node *FolderTreeModel::nodeOf(const QModelIndex &index) const
{
    return index.isValid() ? static_cast<Node *>(index.internalPointer()) : nullptr;
}

const std::vector<FolderTreeModel::Node *> &FolderTreeModel::rowsOf(const Node *node) const
{
    if (!node)
        return m_rootRows;
    if (node->reading && !node->readOnce)
        return node->placeholderRows;
    return node->shown;
}

QModelIndex FolderTreeModel::indexOf(const Node *node) const
{
    if (!node)
        return {};
    const std::vector<Node *> &rows = rowsOf(node->parent);
    if (node->row < 0 || node->row >= static_cast<int>(rows.size()) || rows[static_cast<std::size_t>(node->row)] != node)
        return {}; // not shown (filtered)
    if (node->parent && !indexOf(node->parent).isValid())
        return {};
    return createIndex(node->row, 0, const_cast<Node *>(node));
}

QModelIndex FolderTreeModel::index(int row, int column, const QModelIndex &parent) const
{
    if (column != 0 || row < 0)
        return {};
    const Node *parentNode = nodeOf(parent);
    const std::vector<Node *> &rows = rowsOf(parentNode);
    if (row >= static_cast<int>(rows.size()))
        return {};
    return createIndex(row, 0, rows[static_cast<std::size_t>(row)]);
}

QModelIndex FolderTreeModel::parent(const QModelIndex &child) const
{
    const Node *node = nodeOf(child);
    if (!node || !node->parent)
        return {};
    return createIndex(node->parent->row, 0, node->parent);
}

int FolderTreeModel::rowCount(const QModelIndex &parent) const
{
    if (parent.column() > 0)
        return 0;
    return static_cast<int>(rowsOf(nodeOf(parent)).size());
}

int FolderTreeModel::columnCount(const QModelIndex &) const
{
    return 1;
}

bool FolderTreeModel::hasChildren(const QModelIndex &parent) const
{
    const Node *node = nodeOf(parent);
    if (!node)
        return !m_rootRows.empty();
    if (node->kind == NodeKind::Placeholder)
        return false;
    // An arrow until a read shows there are no subfolders.
    return !node->readOnce || !node->shown.empty();
}

QVariant FolderTreeModel::data(const QModelIndex &index, int role) const
{
    const Node *node = nodeOf(index);
    if (!node)
        return {};
    switch (role) {
    case Qt::DisplayRole:
        switch (node->kind) {
        case NodeKind::Placeholder:
            return m_texts.reading;
        case NodeKind::Home:
            return m_texts.home.isEmpty() ? node->path : m_texts.home;
        case NodeKind::Desktop:
            return m_texts.desktop.isEmpty() ? node->path : m_texts.desktop;
        case NodeKind::Documents:
            return m_texts.documents.isEmpty() ? node->path : m_texts.documents;
        case NodeKind::Downloads:
            return m_texts.downloads.isEmpty() ? node->path : m_texts.downloads;
        case NodeKind::Volume:
            return node->label;
        case NodeKind::Folder:
            return node->name;
        }
        return {};
    case Qt::ToolTipRole:
        if (!node->parent)
            return QDir::toNativeSeparators(node->path);
        return {};
    case PathRole:
        return node->path;
    case NodeKindRole:
        return static_cast<int>(node->kind);
    case IsLinkRole:
        return node->link;
    case IsHiddenRole:
        return node->hidden;
    case OnCurrentPathRole:
        return isOnCurrentPath(node);
    case IsPlaceholderRole:
        return node->kind == NodeKind::Placeholder;
    default:
        return {};
    }
}

void FolderTreeModel::setRoots(const QList<TreeRoot> &roots)
{
    beginResetModel();
    for (const auto &root : m_roots)
        forgetSubtree(root.get());
    m_roots.clear();
    m_rootRows.clear();
    m_selected = nullptr;
    m_currentRoot = nullptr;
    for (const TreeRoot &root : roots) {
        auto node = std::make_unique<Node>();
        node->root = node.get();
        node->kind = kindOf(root.kind);
        node->path = root.path;
        node->norm = TargetComparer::standard().normalizedPath(root.path);
        node->label = root.label;
        node->row = static_cast<int>(m_rootRows.size());
        m_rootRows.push_back(node.get());
        m_roots.push_back(std::move(node));
    }
    endResetModel();
    updateWatches();
    runWalks();
}

void FolderTreeModel::setShowHidden(bool show)
{
    if (m_showHidden == show)
        return;
    m_showHidden = show;
    for (Node *root : m_rootRows)
        refilter(root);
    if (m_selected && !indexOf(m_selected).isValid())
        emit selectionChanged();
    updateWatches();
}

std::vector<FolderTreeModel::Node *> FolderTreeModel::filtered(const Node *node) const
{
    std::vector<Node *> result;
    result.reserve(node->all.size());
    for (const auto &child : node->all) {
        if (m_showHidden || !child->hidden)
            result.push_back(child.get());
    }
    return result;
}

void FolderTreeModel::refilter(Node *node)
{
    if (node->readOnce)
        setShownChildren(node, filtered(node));
    for (const auto &child : node->all)
        refilter(child.get());
}

void FolderTreeModel::setShownChildren(Node *node, std::vector<Node *> target)
{
    const QModelIndex parentIndex = indexOf(node);
    std::vector<Node *> &rows = node->shown;
    const auto renumber = [&rows](std::size_t from) {
        for (std::size_t i = from; i < rows.size(); ++i)
            rows[i]->row = static_cast<int>(i);
    };
    if (!parentIndex.isValid()) {
        // The node itself is not shown (a filtered hidden branch): no view knows its rows.
        rows = std::move(target);
        renumber(0);
        return;
    }

    // Removals, last run first.
    const std::unordered_set<Node *> keep(target.begin(), target.end());
    int i = static_cast<int>(rows.size()) - 1;
    while (i >= 0) {
        if (keep.count(rows[static_cast<std::size_t>(i)])) {
            --i;
            continue;
        }
        const int last = i;
        while (i >= 0 && !keep.count(rows[static_cast<std::size_t>(i)]))
            --i;
        const int first = i + 1;
        beginRemoveRows(parentIndex, first, last);
        rows.erase(rows.begin() + first, rows.begin() + last + 1);
        renumber(static_cast<std::size_t>(first));
        endRemoveRows();
    }

    // Insertions: the remaining rows are in the same order as in `target`.
    const std::unordered_set<Node *> present(rows.begin(), rows.end());
    std::size_t k = 0;
    while (k < target.size()) {
        if (present.count(target[k])) {
            ++k;
            continue;
        }
        const std::size_t start = k;
        while (k < target.size() && !present.count(target[k]))
            ++k;
        beginInsertRows(parentIndex, static_cast<int>(start), static_cast<int>(k) - 1);
        rows.insert(rows.begin() + static_cast<std::ptrdiff_t>(start),
                    target.begin() + static_cast<std::ptrdiff_t>(start),
                    target.begin() + static_cast<std::ptrdiff_t>(k));
        renumber(start);
        endInsertRows();
    }

    if (rows != target) {
        // The order of the kept rows changed (another collation): show it as a new layout.
        emit layoutAboutToBeChanged({QPersistentModelIndex(parentIndex)});
        const QModelIndexList before = persistentIndexList();
        rows = std::move(target);
        renumber(0);
        QModelIndexList after;
        after.reserve(before.size());
        for (const QModelIndex &index : before)
            after.append(indexOf(nodeOf(index)));
        changePersistentIndexList(before, after);
        emit layoutChanged({QPersistentModelIndex(parentIndex)});
    }
}

void FolderTreeModel::forgetSubtree(Node *node)
{
    if (auto it = m_reads.find(node); it != m_reads.end()) {
        it->second.future.cancel();
        m_reads.erase(it);
    }
    if (m_selected == node)
        m_selected = nullptr;
    if (m_currentRoot == node)
        m_currentRoot = nullptr;
    m_watches.erase(node);
    m_brokenWatches.erase(node);
    m_hinted.erase(node);
    for (const auto &child : node->all)
        forgetSubtree(child.get());
}

void FolderTreeModel::startRead(Node *node)
{
    if (!node || node->kind == NodeKind::Placeholder || node->reading)
        return;

    std::unique_ptr<FolderSource> source = m_registry.open(FolderTarget{node->path});
    if (!source) {
        applyRead(node, TreeRead{});
        return;
    }

    if (!node->readOnce) {
        const QModelIndex index = indexOf(node);
        if (index.isValid())
            beginInsertRows(index, 0, 0);
        node->placeholder = std::make_unique<Node>();
        node->placeholder->parent = node;
        node->placeholder->root = node->root;
        node->placeholder->kind = NodeKind::Placeholder;
        node->placeholderRows = {node->placeholder.get()};
        node->reading = true;
        if (index.isValid())
            endInsertRows();
    } else {
        node->reading = true;
    }

    QStringList ancestors;
    for (const Node *a = node->parent; a; a = a->parent)
        ancestors.append(a->path);

    ++m_readsStarted;
    PendingRead pending;
    pending.future = source->read().then(
        QThreadPool::globalInstance(),
        [path = node->path, link = node->link, ancestors, locale = m_collationLocale](
            FolderReadResult result) {
            return prepareTreeRead(result, path, link, ancestors, locale);
        });
    pending.source = std::move(source);
    pending.watcher = std::make_unique<QFutureWatcher<TreeRead>>();
    connect(pending.watcher.get(), &QFutureWatcher<TreeRead>::finished, this,
            [this, node] { onReadFinished(node); });
    pending.watcher->setFuture(pending.future);
    m_reads.emplace(node, std::move(pending));
}

void FolderTreeModel::onReadFinished(Node *node)
{
    auto it = m_reads.find(node);
    if (it == m_reads.end())
        return;
    QFuture<TreeRead> future = it->second.future;
    // The watcher is in the middle of emitting: delete it later.
    it->second.watcher.release()->deleteLater();
    m_reads.erase(it);

    TreeRead read;
    if (!future.isCanceled() && future.resultCount() > 0)
        read = future.takeResult();
    const QString path = node->path;
    applyRead(node, std::move(read));
    updateWatches();
    if (m_hinted.count(node) && !m_hintTimer.isActive())
        m_hintTimer.start(); // hints came while it was read
    emit readFinished(path);
    runWalks();
}

void FolderTreeModel::applyRead(Node *node, TreeRead read)
{
    if (node->reading && !node->readOnce) {
        const QModelIndex index = indexOf(node);
        if (index.isValid())
            beginRemoveRows(index, 0, 0);
        node->reading = false;
        node->readOnce = true;
        if (index.isValid())
            endRemoveRows();
        node->placeholderRows.clear();
        node->placeholder.reset();
    } else {
        node->reading = false;
        node->readOnce = true;
    }

    // Children that are still there keep their nodes (and their expanded branches).
    const Qt::CaseSensitivity cs = caseFor(node->norm);
    QHash<QString, std::size_t> oldByKey;
    for (std::size_t i = 0; i < node->all.size(); ++i)
        oldByKey.insert(node->all[i]->key, i);

    std::vector<std::unique_ptr<Node>> all;
    all.reserve(static_cast<std::size_t>(read.children.size()));
    for (const TreeRead::Child &child : std::as_const(read.children)) {
        const QString key = nameKey(child.name, cs);
        std::unique_ptr<Node> childNode;
        if (auto found = oldByKey.find(key); found != oldByKey.end() && node->all[*found]) {
            childNode = std::move(node->all[*found]);
        } else {
            childNode = std::make_unique<Node>();
            childNode->parent = node;
            childNode->root = node->root;
            childNode->key = key;
            childNode->path = joinPath(node->path, child.name);
            childNode->norm = TargetComparer::standard().normalizedPath(childNode->path);
        }
        childNode->name = child.name;
        childNode->hidden = child.isHidden;
        childNode->link = child.isLink;
        all.push_back(std::move(childNode));
    }

    std::vector<std::unique_ptr<Node>> removed;
    for (auto &old : node->all) {
        if (old)
            removed.push_back(std::move(old));
    }
    node->all = std::move(all);
    setShownChildren(node, filtered(node));
    for (const auto &gone : removed)
        forgetSubtree(gone.get());
    removed.clear();

    if (node->expanded && node->shown.empty()) {
        // No subfolders: nothing to keep expanded.
        node->expanded = false;
        emit expandedChanged(indexOf(node), false);
        emit expandedPathsChanged();
    }
}

void FolderTreeModel::setExpandedFlag(Node *node, bool expanded, bool reread)
{
    if (node->expanded != expanded) {
        node->expanded = expanded;
        emit expandedChanged(indexOf(node), expanded);
        emit expandedPathsChanged();
        updateWatches();
    }
    if (expanded && reread)
        startRead(node);
}

void FolderTreeModel::setWatcherFactory(platform::FolderWatcherFactory factory)
{
    m_watcherFactory = std::move(factory);
    m_watches.clear();
    m_brokenWatches.clear();
    updateWatches();
}

QStringList FolderTreeModel::watchedPaths() const
{
    QStringList paths;
    const std::function<void(const Node *)> visit = [&](const Node *node) {
        if (m_watches.count(const_cast<Node *>(node)))
            paths.append(node->path);
        for (const auto &child : node->all)
            visit(child.get());
    };
    for (const Node *root : m_rootRows)
        visit(root);
    return paths;
}

void FolderTreeModel::updateWatches()
{
    // The shown expanded nodes that have been read, in tree order.
    std::vector<Node *> wanted;
    const std::function<void(Node *)> visit = [&](Node *node) {
        if (static_cast<int>(wanted.size()) >= kMaxWatches || !node->expanded)
            return;
        if (node->readOnce && !isHeld(node))
            wanted.push_back(node);
        for (Node *child : node->shown)
            visit(child);
    };
    for (Node *root : m_rootRows)
        visit(root);

    const std::unordered_set<Node *> keep(wanted.begin(), wanted.end());
    for (auto it = m_watches.begin(); it != m_watches.end();) {
        if (!keep.count(it->first) || m_brokenWatches.count(it->first))
            it = m_watches.erase(it);
        else
            ++it;
    }
    m_brokenWatches.clear();
    if (!m_watcherFactory)
        return;
    for (Node *node : wanted) {
        if (m_watches.count(node))
            continue;
        std::unique_ptr<platform::FolderWatcher> watcher = m_watcherFactory(node->path);
        if (!watcher)
            continue;
        connect(watcher.get(), &platform::FolderWatcher::changed, this,
                [this, node] { onWatchHint(node); });
        connect(watcher.get(), &platform::FolderWatcher::failed, this, [this, node] {
            m_brokenWatches.insert(node);
            onWatchHint(node);
        });
        m_watches.emplace(node, std::move(watcher));
    }
}

bool FolderTreeModel::isHeld(const Node *node) const
{
    return std::any_of(m_heldFolders.begin(), m_heldFolders.end(), [node](const QString &held) {
        return TargetComparer::standard().isAtOrInside(held, node->path);
    });
}

void FolderTreeModel::setHeldFolders(const QStringList &paths)
{
    if (m_heldFolders == paths)
        return;
    std::vector<Node *> held; // expanded nodes that were not watched because of `paths`
    const std::function<void(Node *)> visit = [&](Node *node) {
        if (node->expanded && node->readOnce && isHeld(node))
            held.push_back(node);
        for (const auto &child : node->all)
            visit(child.get());
    };
    if (!m_heldFolders.isEmpty()) {
        for (Node *root : m_rootRows)
            visit(root);
    }
    m_heldFolders = paths;
    updateWatches();
    for (Node *node : held) {
        if (!isHeld(node))
            onWatchHint(node); // what happened meanwhile
    }
}

void FolderTreeModel::renameFolder(const QString &from, const QString &to)
{
    // The same folder may be shown under several roots (the home folder and its drive).
    std::vector<Node *> found;
    const std::function<void(Node *)> search = [&](Node *node) {
        for (const auto &child : node->all) {
            if (TargetComparer::standard().pathsEqual(child->path, from))
                found.push_back(child.get());
            else if (TargetComparer::standard().isAtOrInside(child->path, from))
                search(child.get());
        }
    };
    for (Node *root : m_rootRows)
        search(root);
    if (found.empty())
        return;
    for (Node *node : found) {
        const std::function<void(Node *, const QString &)> move = [&](Node *moved, const QString &path) {
            moved->path = path;
            moved->norm = TargetComparer::standard().normalizedPath(path);
            for (const auto &child : moved->all)
                move(child.get(), joinPath(path, child->name));
        };
        node->name = QFileInfo(to).fileName();
        node->key = nameKey(node->name, caseFor(node->parent->norm));
        move(node, joinPath(node->parent->path, node->name));
        const QModelIndex index = indexOf(node);
        if (index.isValid())
            emit dataChanged(index, index);
        // A read of the parent that runs may still find the old name: a new one instead.
        if (auto it = m_reads.find(node->parent); it != m_reads.end()) {
            it->second.future.cancel();
            m_reads.erase(it);
            node->parent->reading = false;
        }
        startRead(node->parent);
    }
    emit expandedPathsChanged();
    emit selectionChanged();
}

void FolderTreeModel::onWatchHint(Node *node)
{
    m_hinted.insert(node);
    if (!m_hintTimer.isActive())
        m_hintTimer.start();
}

void FolderTreeModel::rereadHinted()
{
    // One at a time: a read may end at once and drop other nodes. A node being read stays
    // hinted: it is read once more when that read is done.
    for (;;) {
        const auto it = std::find_if(m_hinted.begin(), m_hinted.end(),
                                     [](const Node *node) { return !node->reading; });
        if (it == m_hinted.end())
            return;
        Node *node = *it;
        m_hinted.erase(it);
        startRead(node);
    }
}

void FolderTreeModel::expand(const QModelIndex &index)
{
    Node *node = nodeOf(index);
    if (!node || node->kind == NodeKind::Placeholder || node->expanded)
        return;
    setExpandedFlag(node, true, true);
}

void FolderTreeModel::collapse(const QModelIndex &index)
{
    Node *node = nodeOf(index);
    if (!node || !node->expanded)
        return;
    setExpandedFlag(node, false, false);
}

bool FolderTreeModel::isExpanded(const QModelIndex &index) const
{
    const Node *node = nodeOf(index);
    return node && node->expanded;
}

bool FolderTreeModel::isReading(const QModelIndex &index) const
{
    const Node *node = nodeOf(index);
    return node && node->reading;
}

QStringList FolderTreeModel::expandedPaths() const
{
    QStringList paths;
    const std::function<void(const Node *)> visit = [&](const Node *node) {
        if (node->expanded)
            paths.append(node->path);
        for (const auto &child : node->all)
            visit(child.get());
    };
    for (const Node *root : m_rootRows)
        visit(root);
    return paths;
}

void FolderTreeModel::expandPath(const QString &path)
{
    if (path.isEmpty())
        return;
    m_walks.push_back(Walk{path, true, false});
    runWalks();
}

void FolderTreeModel::followPath(const QString &path)
{
    if (path.isEmpty())
        return;
    auto it = std::find_if(m_walks.begin(), m_walks.end(), [](const Walk &w) { return w.follow; });
    if (it != m_walks.end())
        it->path = path; // the newer folder wins
    else
        m_walks.push_back(Walk{path, false, true});
    runWalks();
}

void FolderTreeModel::runWalks()
{
    if (m_runningWalks)
        return; // the running loop sees the change
    m_runningWalks = true;
    for (std::size_t i = 0; i < m_walks.size();) {
        const Walk walk = m_walks[i];
        if (runWalk(walk))
            m_walks.erase(m_walks.begin() + static_cast<std::ptrdiff_t>(i));
        else
            ++i;
    }
    m_runningWalks = false;
}

FolderTreeModel::Node *FolderTreeModel::bestRoot(const QString &normalizedPath) const
{
    const Qt::CaseSensitivity cs = caseFor(normalizedPath);
    Node *best = nullptr;
    for (Node *root : m_rootRows) {
        if (isSameOrInside(normalizedPath, root->norm, cs)
            && (!best || root->norm.size() > best->norm.size()))
            best = root;
    }
    return best;
}

FolderTreeModel::Node *FolderTreeModel::findShownChild(const Node *node, const QString &name) const
{
    const QString key = nameKey(name, caseFor(node->norm));
    for (Node *child : node->shown) {
        if (child->key == key)
            return child;
    }
    return nullptr;
}

bool FolderTreeModel::runWalk(const Walk &walk)
{
    if (m_rootRows.empty())
        return false; // the roots are still coming
    const QString target = TargetComparer::standard().normalizedPath(walk.path);
    Node *node = bestRoot(target);
    if (!node)
        return true; // not under any root

    const QStringList parts = target.mid(node->norm.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    std::vector<Node *> chain{node};
    for (const QString &part : parts) {
        if (!node->readOnce) {
            startRead(node); // without expanding; nothing visible changes yet
            return false;
        }
        Node *child = findShownChild(node, part);
        if (!child)
            return !node->reading; // wait for a read in progress; else it cannot be reached
        chain.push_back(child);
        node = child;
    }

    const std::size_t expandCount = walk.expandLast ? chain.size() : chain.size() - 1;
    for (std::size_t i = 0; i < expandCount; ++i) {
        Node *n = chain[i];
        if (!n->expanded)
            setExpandedFlag(n, true, !n->readOnce);
    }
    if (walk.follow) {
        setCurrent(chain.front(), walk.path);
        m_selected = node;
        emit selectionChanged();
        emit revealRequested(indexOf(node));
    }
    return true;
}

bool FolderTreeModel::isOnCurrentPath(const Node *node) const
{
    if (!m_currentRoot || node->root != m_currentRoot || node->kind == NodeKind::Placeholder)
        return false;
    return isSameOrInside(m_currentPathNormalized, node->norm, caseFor(m_currentPathNormalized));
}

void FolderTreeModel::emitCurrentPathChanged(Node *root, const QString &normalizedPath)
{
    if (!root)
        return;
    const QStringList parts =
        normalizedPath.mid(root->norm.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    const Node *node = root;
    const QList<int> roles{OnCurrentPathRole};
    for (qsizetype i = 0;; ++i) {
        const QModelIndex index = indexOf(node);
        if (index.isValid())
            emit dataChanged(index, index, roles);
        if (i >= parts.size() || !node->readOnce)
            break;
        node = findShownChild(node, parts[i]);
        if (!node)
            break;
    }
}

void FolderTreeModel::setCurrent(Node *root, const QString &path)
{
    Node *oldRoot = m_currentRoot;
    const QString oldPath = m_currentPathNormalized;
    m_currentRoot = root;
    m_currentPath = path;
    m_currentPathNormalized = TargetComparer::standard().normalizedPath(path);
    emitCurrentPathChanged(oldRoot, oldPath);
    emitCurrentPathChanged(root, m_currentPathNormalized);
}

QModelIndex FolderTreeModel::selectedIndex() const
{
    return indexOf(m_selected);
}

QString FolderTreeModel::selectedPath() const
{
    return m_selected ? m_selected->path : QString();
}

void FolderTreeModel::select(const QModelIndex &index)
{
    Node *node = nodeOf(index);
    if (!node || node->kind == NodeKind::Placeholder || node == m_selected)
        return;
    m_selected = node;
    emit selectionChanged();
}

QModelIndex FolderTreeModel::indexForPath(const QString &path) const
{
    const QString target = TargetComparer::standard().normalizedPath(path);
    const Node *node = bestRoot(target);
    if (!node)
        return {};
    const QStringList parts = target.mid(node->norm.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        node = findShownChild(node, part);
        if (!node)
            return {};
    }
    return indexOf(node);
}

} // namespace duo::core
