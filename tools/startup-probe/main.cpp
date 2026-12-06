// startup-probe: measures the time from process start to the first painted main window.
// See README.md for the method.

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

long long nowMicros()
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::microseconds>(now).count();
}

// Starts the app once and returns milliseconds from CreateProcess to the first paint,
// or a negative value when the app did not report.
double launchOnce(const fs::path& exe, const fs::path& stampFile, const std::wstring& appArgs)
{
    std::error_code ignored;
    fs::remove(stampFile, ignored);
    SetEnvironmentVariableW(L"DUO_STARTUP_PROBE", stampFile.c_str());

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring commandLine = L"\"" + exe.wstring() + L"\" " + appArgs;
    const std::wstring workDir = exe.parent_path().wstring();
    const long long start = nowMicros();
    if (!CreateProcessW(exe.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        workDir.c_str(), &si, &pi)) {
        std::fprintf(stderr, "cannot start %ls (error %lu)\n", exe.c_str(), GetLastError());
        return -1;
    }
    if (WaitForSingleObject(pi.hProcess, 30000) != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 1);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    std::ifstream stamp(stampFile);
    long long painted = 0;
    if (!(stamp >> painted)) {
        return -1;
    }
    return static_cast<double>(painted - start) / 1000.0;
}

// Copies a folder with unbuffered I/O, so the copies are not in the file cache.
bool copyUnbuffered(const fs::path& from, const fs::path& to)
{
    fs::create_directories(to);
    for (const auto& entry : fs::recursive_directory_iterator(from)) {
        const fs::path target = to / fs::relative(entry.path(), from);
        if (entry.is_directory()) {
            fs::create_directories(target);
        } else if (!CopyFileExW(entry.path().c_str(), target.c_str(), nullptr, nullptr, nullptr,
                                COPY_FILE_NO_BUFFERING)) {
            std::fprintf(stderr, "cannot copy %ls (error %lu)\n", entry.path().c_str(), GetLastError());
            return false;
        }
    }
    return true;
}

double median(std::vector<double> values)
{
    if (values.empty()) {
        return -1;
    }
    std::sort(values.begin(), values.end());
    const std::size_t mid = values.size() / 2;
    return values.size() % 2 ? values[mid] : (values[mid - 1] + values[mid]) / 2.0;
}

void printSeries(const char* name, const std::vector<double>& values)
{
    std::printf("%s:", name);
    for (const double v : values) {
        std::printf(" %.0f", v);
    }
    std::printf(" ms; median %.0f ms\n", median(values));
}

} // namespace

int wmain(int argc, wchar_t** argv)
{
    fs::path exe;
    fs::path work = fs::temp_directory_path() / L"duo-startup-probe";
    int runs = 5;
    bool warm = true;
    bool cold = true;
    std::wstring appArgs; // extra command line for the app (e.g. --left DIR)
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--runs" && i + 1 < argc) {
            runs = std::stoi(argv[++i]);
        } else if (arg == L"--work" && i + 1 < argc) {
            work = argv[++i];
        } else if (arg == L"--app-args" && i + 1 < argc) {
            appArgs = argv[++i];
        } else if (arg == L"--warm-only") {
            cold = false;
        } else if (arg == L"--cold-only") {
            warm = false;
        } else if (exe.empty()) {
            exe = fs::absolute(arg);
        }
    }
    if (exe.empty()) {
        std::fprintf(stderr,
                     "usage: startup-probe <path to duo.exe> [--runs N] [--work DIR] "
                     "[--warm-only | --cold-only] [--app-args \"ARGS\"]\n");
        return 2;
    }
    fs::create_directories(work);
    const fs::path stamp = work / L"first-paint.txt";

    if (warm) {
        std::vector<double> times;
        launchOnce(exe, stamp, appArgs); // not counted: brings the files into the cache
        for (int i = 0; i < runs; ++i) {
            times.push_back(launchOnce(exe, stamp, appArgs));
        }
        printSeries("warm start to first paint", times);
    }
    if (cold) {
        // Each run starts a fresh unbuffered copy of the app folder, so the app's own
        // files (exe, Qt DLLs, plugins) come from disk. Windows system DLLs stay cached.
        std::vector<double> times;
        for (int i = 0; i < runs; ++i) {
            const fs::path copy = work / (L"cold-" + std::to_wstring(GetTickCount64()));
            if (!copyUnbuffered(exe.parent_path(), copy)) {
                return 1;
            }
            times.push_back(launchOnce(copy / exe.filename(), stamp, appArgs));
            std::error_code ignored;
            fs::remove_all(copy, ignored);
        }
        printSeries("cold start to first paint (fresh unbuffered copy)", times);
    }
    return 0;
}
