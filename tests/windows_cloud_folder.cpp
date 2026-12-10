#include "windows_cloud_folder.h"

#include <QDir>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <winternl.h> // NTSTATUS, for cfapi.h

#include <cfapi.h>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace duo::tests {

namespace {

constexpr qint64 kBlock = 1024 * 1024;

QString textOf(HRESULT result)
{
    return QStringLiteral("0x%1 %2")
        .arg(static_cast<quint32>(result), 8, 16, QLatin1Char('0'))
        .arg(qt_error_string(static_cast<int>(result)));
}

class Folder : public WindowsCloudFolder
{
public:
    explicit Folder(const QString &path)
        : m_path(QDir::toNativeSeparators(path).toStdWString())
    {
    }
    ~Folder() override
    {
        m_ends = true;
        std::vector<std::thread> threads;
        {
            const std::lock_guard lock(m_mutex);
            threads.swap(m_threads);
        }
        for (std::thread &thread : threads)
            thread.join();
        if (m_connected)
            CfDisconnectSyncRoot(m_key);
        if (m_registered)
            CfUnregisterSyncRoot(m_path.c_str());
    }

    HRESULT open()
    {
        CF_SYNC_REGISTRATION registration{};
        registration.StructSize = sizeof(registration);
        registration.ProviderName = L"DUO Test - Personal";
        registration.ProviderVersion = L"1";
        registration.ProviderId = {0x6f1d2c8a, 0x29a0, 0x4d55, {0x9a, 0x11, 0x0d, 0x55, 0x0f, 0x11, 0xe5, 0x29}};
        CF_SYNC_POLICIES policies{};
        policies.StructSize = sizeof(policies);
        policies.Hydration.Primary.us = CF_HYDRATION_POLICY_FULL;
        policies.Population.Primary.us = CF_POPULATION_POLICY_ALWAYS_FULL;
        HRESULT result = CfRegisterSyncRoot(m_path.c_str(), &registration, &policies, CF_REGISTER_FLAG_NONE);
        if (FAILED(result))
            return result;
        m_registered = true;
        const CF_CALLBACK_REGISTRATION callbacks[] = {{CF_CALLBACK_TYPE_FETCH_DATA, &Folder::onFetch},
                                                      CF_CALLBACK_REGISTRATION_END};
        result = CfConnectSyncRoot(m_path.c_str(), callbacks, this, CF_CONNECT_FLAG_NONE, &m_key);
        m_connected = SUCCEEDED(result);
        return result;
    }

    bool addFile(const QString &name, qint64 size) override
    {
        const std::wstring file = name.toStdWString();
        CF_PLACEHOLDER_CREATE_INFO info{};
        info.RelativeFileName = file.c_str();
        info.FileIdentity = L"x";
        info.FileIdentityLength = 2;
        info.Flags = CF_PLACEHOLDER_CREATE_FLAG_MARK_IN_SYNC;
        info.FsMetadata.FileSize.QuadPart = size;
        info.FsMetadata.BasicInfo.FileAttributes = FILE_ATTRIBUTE_NORMAL;
        LARGE_INTEGER time{};
        time.QuadPart = 133000000000000000LL; // June 2022
        info.FsMetadata.BasicInfo.CreationTime = info.FsMetadata.BasicInfo.LastWriteTime = time;
        info.FsMetadata.BasicInfo.ChangeTime = info.FsMetadata.BasicInfo.LastAccessTime = time;
        return SUCCEEDED(CfCreatePlaceholders(m_path.c_str(), &info, 1, CF_CREATE_FLAG_NONE, nullptr))
               && SUCCEEDED(info.Result);
    }

private:
    static void CALLBACK onFetch(const CF_CALLBACK_INFO *info, const CF_CALLBACK_PARAMETERS *parameters)
    {
        auto *folder = static_cast<Folder *>(info->CallbackContext);
        ++folder->requests;
        CF_OPERATION_INFO operation{};
        operation.StructSize = sizeof(operation);
        operation.Type = CF_OPERATION_TYPE_TRANSFER_DATA;
        operation.ConnectionKey = info->ConnectionKey;
        operation.TransferKey = info->TransferKey;
        operation.RequestKey = info->RequestKey;
        const qint64 from = parameters->FetchData.RequiredFileOffset.QuadPart;
        const qint64 to = from + parameters->FetchData.RequiredLength.QuadPart;
        const std::lock_guard lock(folder->m_mutex);
        folder->m_threads.emplace_back([folder, operation, from, to] { folder->send(operation, from, to); });
    }

    void send(const CF_OPERATION_INFO &operation, qint64 from, qint64 to)
    {
        std::vector<char> data;
        for (qint64 at = from; at < to;) {
            while (silent && !m_ends)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            for (int ms = blockDelayMs; ms > 0 && !m_ends; ms -= 10)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            const qint64 length = std::min(kBlock, to - at);
            data.resize(static_cast<std::size_t>(length));
            for (qint64 i = 0; i < length; ++i)
                data[static_cast<std::size_t>(i)] = byteAt(at + i);
            CF_OPERATION_PARAMETERS parameters{};
            parameters.ParamSize = RTL_SIZEOF_THROUGH_FIELD(CF_OPERATION_PARAMETERS, TransferData);
            parameters.TransferData.CompletionStatus = m_ends ? static_cast<NTSTATUS>(0xC0000001L) : 0;
            parameters.TransferData.Buffer = data.data();
            parameters.TransferData.Offset.QuadPart = at;
            parameters.TransferData.Length.QuadPart = length;
            if (FAILED(CfExecute(&operation, &parameters)) || m_ends)
                return; // nobody waits for it any more
            at += length;
        }
    }

    std::wstring m_path;
    CF_CONNECTION_KEY m_key{};
    bool m_registered = false;
    bool m_connected = false;
    std::atomic<bool> m_ends{false};
    std::mutex m_mutex;
    std::vector<std::thread> m_threads;
};

} // namespace

std::unique_ptr<WindowsCloudFolder> WindowsCloudFolder::create(const QString &path, QString *why)
{
    auto folder = std::make_unique<Folder>(path);
    const HRESULT result = folder->open();
    if (SUCCEEDED(result))
        return folder;
    *why = textOf(result);
    return nullptr;
}

} // namespace duo::tests
