#include "duo/core/transfers/action_step.h"

#include "transfer_files.h"

#include <QCryptographicHash>

namespace duo::core {

using namespace transfers_detail;

bool ObjectStamp::matches(const ObjectStamp &other) const
{
    return kind != Kind::Missing && kind == other.kind && size == other.size && modifiedMs == other.modifiedMs
           && (kind != Kind::Link || content == other.content);
}

ObjectStamp stampOf(const QString &path)
{
    const QFileInfo info(path);
    ObjectStamp stamp;
    if (!existsAt(info))
        return stamp;
    if (isLink(info)) { // its own target, not what is behind it
        stamp.kind = ObjectStamp::Kind::Link;
        stamp.content = info.isJunction() ? info.junctionTarget() : info.readSymLink();
    } else if (isFolder(info)) {
        stamp.kind = ObjectStamp::Kind::Folder;
    } else {
        stamp.kind = ObjectStamp::Kind::File;
        stamp.size = sizeOf(info);
        stamp.modifiedMs = modifiedUtcOf(info).toMSecsSinceEpoch();
    }
    return stamp;
}

QString folderDigest(const QString &folder)
{
    QCryptographicHash hash(QCryptographicHash::Sha1);
    QStringList folders{folder};
    while (!folders.isEmpty()) {
        const QString current = folders.takeLast();
        for (const QFileInfo &child : childrenOf(current)) {
            const QString path = child.absoluteFilePath();
            const ObjectStamp stamp = stampOf(path);
            const QStringList parts{path.mid(folder.size()), QString::number(int(stamp.kind)),
                                    QString::number(stamp.size), QString::number(stamp.modifiedMs), stamp.content};
            hash.addData((parts.join(QLatin1Char('|')) + QLatin1Char('\n')).toUtf8());
            if (stamp.kind == ObjectStamp::Kind::Folder)
                folders.append(path);
        }
    }
    return QString::fromLatin1(hash.result().toHex());
}

qint64 ActionStep::files() const
{
    qint64 sum = 0;
    for (const DoneObject &object : objects)
        sum += object.files;
    return sum;
}

qint64 ActionStep::folders() const
{
    qint64 sum = 0;
    for (const DoneObject &object : objects)
        sum += object.folders;
    return sum;
}

} // namespace duo::core
