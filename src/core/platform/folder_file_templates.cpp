#include "duo/core/platform/file_templates.h"

#include <QDir>
#include <QFileInfo>

namespace duo::core::platform {

namespace {

class FolderTemplates final : public FileTemplates
{
public:
    explicit FolderTemplates(QString folder) : m_folder(std::move(folder)) {}

    FileTemplate templateFor(const QString &extension) override
    {
        if (m_folder.isEmpty() || extension.isEmpty())
            return {};
        const QFileInfoList files =
            QDir(m_folder).entryInfoList(QDir::Files | QDir::Hidden | QDir::Readable, QDir::Name | QDir::IgnoreCase);
        for (const QFileInfo &file : files) {
            const QString name = file.fileName();
            const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
            // As the "Ext" column: the part after the last dot; ".gitignore" has none.
            if (dot > 0 && name.mid(dot + 1).compare(extension, Qt::CaseInsensitive) == 0)
                return {file.absoluteFilePath(), {}};
        }
        return {};
    }

private:
    QString m_folder;
};

} // namespace

std::unique_ptr<FileTemplates> createFolderTemplates(const QString &folder)
{
    return std::make_unique<FolderTemplates>(folder);
}

} // namespace duo::core::platform
