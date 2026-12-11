#include "duo/core/platform/file_templates.h"

#include <QDir>
#include <QFileInfo>
#include <QStringList>

#include <optional>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>

namespace duo::core::platform {

namespace {

std::wstring wide(const QString &text)
{
    return text.toStdWString();
}

// A value of the key `key` under HKEY_CLASSES_ROOT; REG_EXPAND_SZ is expanded. Empty: no such value.
std::optional<std::vector<BYTE>> readValue(const QString &key, const wchar_t *name, DWORD flags, DWORD *type)
{
    DWORD size = 0;
    const std::wstring path = wide(key);
    if (RegGetValueW(HKEY_CLASSES_ROOT, path.c_str(), name, flags, type, nullptr, &size) != ERROR_SUCCESS)
        return std::nullopt;
    std::vector<BYTE> bytes(size + sizeof(wchar_t));
    size = static_cast<DWORD>(bytes.size());
    if (RegGetValueW(HKEY_CLASSES_ROOT, path.c_str(), name, flags, type, bytes.data(), &size) != ERROR_SUCCESS)
        return std::nullopt;
    bytes.resize(size);
    return bytes;
}

std::optional<QString> readText(const QString &key, const wchar_t *name)
{
    DWORD type = 0;
    const auto bytes = readValue(key, name, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, &type);
    if (!bytes)
        return std::nullopt;
    QString text = QString::fromWCharArray(reinterpret_cast<const wchar_t *>(bytes->data()),
                                           static_cast<qsizetype>(bytes->size() / sizeof(wchar_t)));
    while (text.endsWith(QChar(0)))
        text.chop(1);
    return text;
}

bool keyExists(const QString &key)
{
    HKEY handle = nullptr;
    const std::wstring path = wide(key);
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, path.c_str(), 0, KEY_READ, &handle) != ERROR_SUCCESS)
        return false;
    RegCloseKey(handle);
    return true;
}

QStringList subkeys(const QString &key)
{
    QStringList names;
    HKEY handle = nullptr;
    const std::wstring path = wide(key);
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, path.c_str(), 0, KEY_READ, &handle) != ERROR_SUCCESS)
        return names;
    wchar_t name[256];
    for (DWORD i = 0;; ++i) {
        DWORD length = 256;
        if (RegEnumKeyExW(handle, i, name, &length, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
            break;
        names << QString::fromWCharArray(name, static_cast<qsizetype>(length));
    }
    RegCloseKey(handle);
    return names;
}

QString knownFolder(REFKNOWNFOLDERID id)
{
    PWSTR path = nullptr;
    QString folder;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &path)))
        folder = QDir::fromNativeSeparators(QString::fromWCharArray(path));
    CoTaskMemFree(path);
    return folder;
}

// A FileName without a folder is looked for where Explorer looks: the user's Templates, the
// common Templates, then Windows\ShellNew.
QString templateFile(const QString &name)
{
    if (name.isEmpty())
        return {};
    if (QDir::isAbsolutePath(name))
        return QFileInfo(name).isFile() ? QDir::fromNativeSeparators(name) : QString();
    const QString windows = QDir::fromNativeSeparators(qEnvironmentVariable("SystemRoot"));
    for (const QString &folder : {knownFolder(FOLDERID_Templates), knownFolder(FOLDERID_CommonTemplates),
                                  windows.isEmpty() ? QString() : windows + QStringLiteral("/ShellNew")}) {
        if (folder.isEmpty())
            continue;
        const QString path = QDir(folder).filePath(name);
        if (QFileInfo(path).isFile())
            return path;
    }
    return {};
}

// One ShellNew key: what a new file gets from it. Empty when it has only a Command (never run here)
// or names a file that is not there.
std::optional<FileTemplate> fromShellNew(const QString &key)
{
    if (!keyExists(key))
        return std::nullopt;
    if (const auto name = readText(key, L"FileName"))
        return FileTemplate{templateFile(*name), {}};
    DWORD type = 0;
    if (const auto bytes = readValue(key, L"Data", RRF_RT_ANY | RRF_NOEXPAND, &type)) {
        FileTemplate made;
        if (type == REG_BINARY) {
            made.data = QByteArray(reinterpret_cast<const char *>(bytes->data()), static_cast<qsizetype>(bytes->size()));
        } else if (type == REG_SZ || type == REG_EXPAND_SZ) {
            QString text = QString::fromWCharArray(reinterpret_cast<const wchar_t *>(bytes->data()),
                                                   static_cast<qsizetype>(bytes->size() / sizeof(wchar_t)));
            while (text.endsWith(QChar(0)))
                text.chop(1);
            made.data = text.toLocal8Bit(); // Explorer writes such a text in the system's code page
        }
        return made;
    }
    return FileTemplate{}; // NullFile, a Command, or nothing usable: an empty file
}

class WindowsFileTemplates final : public FileTemplates
{
public:
    FileTemplate templateFor(const QString &extension) override
    {
        if (extension.isEmpty() || extension.contains(QLatin1Char('\\')) || extension.contains(QLatin1Char('/')))
            return {};
        const QString root = QLatin1Char('.') + extension;
        // The type of the extension first (".docx\Word.Document.12\ShellNew"), then the extension
        // itself, then any other key under it, as the "New" menu of Explorer finds them.
        QStringList keys;
        if (const auto type = readText(root, nullptr); type && !type->isEmpty())
            keys << root + QLatin1Char('\\') + *type + QStringLiteral("\\ShellNew");
        keys << root + QStringLiteral("\\ShellNew");
        for (const QString &sub : subkeys(root))
            keys << root + QLatin1Char('\\') + sub + QStringLiteral("\\ShellNew");
        for (const QString &key : std::as_const(keys)) {
            if (const auto found = fromShellNew(key))
                return *found;
        }
        return {};
    }
};

} // namespace

std::unique_ptr<FileTemplates> createFileTemplates()
{
    return std::make_unique<WindowsFileTemplates>();
}

} // namespace duo::core::platform
