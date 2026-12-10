#include "duo/core/platform/default_app_launcher.h"

#include <QDir>
#include <QFileInfo>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>

namespace duo::core::platform {

namespace {

OpenResult resultOf(DWORD error)
{
    switch (error) {
    case ERROR_NO_ASSOCIATION:
        return {OpenStatus::NoProgram};
    case ERROR_ACCESS_DENIED:
        return {OpenStatus::NoAccess};
    case ERROR_CANCELLED:
        return {OpenStatus::Cancelled};
    default: // "file not found" too: it may be the target of a shortcut or the program
        return {OpenStatus::Failed, qt_error_string(static_cast<int>(error)).trimmed()};
    }
}

OpenResult openItem(const std::wstring &path, const std::wstring &folder)
{
    // The item itself, as Explorer does it, not its path: for the path of a file "report"
    // ShellExecute runs "report.bat" or "report.exe" when there is one beside it.
    PIDLIST_ABSOLUTE item = nullptr;
    const HRESULT parsed = SHParseDisplayName(path.c_str(), nullptr, &item, 0, nullptr);
    if (FAILED(parsed) || !item)
        return resultOf(HRESULT_FACILITY(parsed) == FACILITY_WIN32 ? static_cast<DWORD>(HRESULT_CODE(parsed))
                                                                    : static_cast<DWORD>(parsed));
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    // NOASYNC: this thread has no message loop. NO_UI: the status bar says what is wrong.
    info.fMask = SEE_MASK_IDLIST | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"open";
    info.lpIDList = item;
    info.lpDirectory = folder.c_str();
    info.nShow = SW_SHOWNORMAL;
    const OpenResult result = ShellExecuteExW(&info) ? OpenResult{} : resultOf(GetLastError());
    CoTaskMemFree(item);
    return result;
}

class WindowsDefaultAppLauncher final : public DefaultAppLauncher
{
public:
    OpenResult openPath(const QString &path) override
    {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        const OpenResult result = openItem(QDir::toNativeSeparators(path).toStdWString(),
                                           QDir::toNativeSeparators(QFileInfo(path).absolutePath()).toStdWString());
        if (SUCCEEDED(com))
            CoUninitialize();
        return result;
    }
};

} // namespace

std::unique_ptr<DefaultAppLauncher> createDefaultAppLauncher()
{
    return std::make_unique<WindowsDefaultAppLauncher>();
}

} // namespace duo::core::platform
