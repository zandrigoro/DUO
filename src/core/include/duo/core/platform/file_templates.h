#pragma once

#include <QByteArray>
#include <QString>

#include <memory>

namespace duo::core::platform {

// What a new file starts with, so that its program opens it without a "damaged file" error (task 034).
struct FileTemplate
{
    QString file;    // a file whose data the new one gets; empty: none
    QByteArray data; // or these bytes, when `file` is empty

    bool isEmpty() const { return file.isEmpty() && data.isEmpty(); }
};

// The templates the system has for new files. Windows: "ShellNew" of the Explorer "New" menu
// (HKCR\.ext\...\ShellNew: NullFile, FileName, Data; a Command is never run). Linux: a file with the
// same extension in the XDG Templates folder. macOS: none.
class FileTemplates
{
public:
    virtual ~FileTemplates() = default;

    // The template for new files with `extension` (no dot, any letter case). Empty: none, the file
    // is made empty. Never runs a program.
    virtual FileTemplate templateFor(const QString &extension) = 0;
};

// The ones of this OS.
std::unique_ptr<FileTemplates> createFileTemplates();

// The first file (by name) with the extension in `folder` (the XDG Templates folder of Linux; also
// for tests). An empty `folder`: none.
std::unique_ptr<FileTemplates> createFolderTemplates(const QString &folder);

} // namespace duo::core::platform
