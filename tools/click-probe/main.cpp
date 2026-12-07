// click-probe (Windows only, task 013-fix-1): injects double-clicks the way programmable mouse
// software does (SendInput, two left clicks with 0 ms or a few ms between them, with or
// without a middle-button click) over the folder targets DUO's click probe publishes
// (src/app/click_probe.cpp), and prints whether each target folder was opened.

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct Mode
{
    const char *name;
    bool middleFirst; // a middle click before the double-click (some mouse software does this)
    bool leftDouble;  // the two left clicks
    int gapMs;        // between the two left clicks
    bool expectOpen;
};

const Mode kModes[] = {
    {"left-double-0ms", false, true, 0, true},
    {"left-double-5ms", false, true, 5, true},
    {"left-double-30ms", false, true, 30, true},
    {"middle-then-left-double-0ms", true, true, 0, true},
    {"middle-only", true, false, 0, false},
};

struct Line
{
    std::string name;
    std::string rest;
};

std::vector<Line> readLog(const fs::path &path)
{
    std::vector<Line> lines;
    std::ifstream file(path);
    std::string text;
    while (std::getline(file, text)) {
        std::istringstream in(text);
        Line line;
        long long time = 0;
        in >> line.name >> time;
        std::getline(in, line.rest);
        if (!line.rest.empty() && line.rest.front() == ' ')
            line.rest.erase(0, 1);
        lines.push_back(line);
    }
    return lines;
}

INPUT mouseInput(DWORD flags)
{
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = flags;
    return input;
}

void inject(const Mode &mode, int x, int y)
{
    SetCursorPos(x, y);
    Sleep(80); // as a hand that rests on the row before pressing the button
    if (mode.middleFirst) {
        INPUT middle[] = {mouseInput(MOUSEEVENTF_MIDDLEDOWN), mouseInput(MOUSEEVENTF_MIDDLEUP)};
        SendInput(2, middle, sizeof(INPUT));
    }
    if (!mode.leftDouble)
        return;
    if (mode.gapMs == 0) {
        INPUT all[] = {mouseInput(MOUSEEVENTF_LEFTDOWN), mouseInput(MOUSEEVENTF_LEFTUP),
                       mouseInput(MOUSEEVENTF_LEFTDOWN), mouseInput(MOUSEEVENTF_LEFTUP)};
        SendInput(4, all, sizeof(INPUT));
        return;
    }
    INPUT first[] = {mouseInput(MOUSEEVENTF_LEFTDOWN), mouseInput(MOUSEEVENTF_LEFTUP)};
    SendInput(2, first, sizeof(INPUT));
    Sleep(static_cast<DWORD>(mode.gapMs));
    INPUT second[] = {mouseInput(MOUSEEVENTF_LEFTDOWN), mouseInput(MOUSEEVENTF_LEFTUP)};
    SendInput(2, second, sizeof(INPUT));
}

struct FindWindowData
{
    DWORD pid;
    HWND hwnd;
};

BOOL CALLBACK findWindowOfProcess(HWND hwnd, LPARAM param)
{
    auto *data = reinterpret_cast<FindWindowData *>(param);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == data->pid && IsWindowVisible(hwnd) && GetWindow(hwnd, GW_OWNER) == nullptr) {
        data->hwnd = hwnd;
        return FALSE;
    }
    return TRUE;
}

// Runs DUO once with the click probe and one injection mode. Returns the number of cases whose
// result was not the expected one (-1 when the run did not finish).
int runMode(const fs::path &exe, const fs::path &work, const fs::path &log, const Mode &mode)
{
    std::error_code ignored;
    fs::remove(log, ignored);
    SetEnvironmentVariableW(L"DUO_CLICK_PROBE", log.c_str());
    SetEnvironmentVariableW(L"DUO_CLICK_PROBE_FOLDER", work.c_str());
    std::wstring commandLine = L"\"" + exe.wstring() + L"\" --left \"" + work.wstring()
                               + L"\" --right \"" + work.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    const std::wstring workDir = exe.parent_path().wstring();
    if (!CreateProcessW(exe.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        workDir.c_str(), &si, &pi)) {
        std::fprintf(stderr, "cannot start %ls (error %lu)\n", exe.c_str(), GetLastError());
        return -1;
    }

    std::printf("\n=== %s ===\n", mode.name);
    std::size_t handled = 0; // targets already clicked
    bool finished = false;
    const ULONGLONG deadline = GetTickCount64() + 90000;
    while (GetTickCount64() < deadline) {
        if (WaitForSingleObject(pi.hProcess, 20) == WAIT_OBJECT_0) {
            finished = true;
            break;
        }
        const std::vector<Line> lines = readLog(log);
        std::size_t targets = 0;
        for (const Line &line : lines) {
            if (line.name != "target")
                continue;
            if (++targets <= handled)
                continue;
            std::istringstream in(line.rest);
            std::string name;
            int x = 0;
            int y = 0;
            in >> name >> x >> y;
            FindWindowData data{pi.dwProcessId, nullptr};
            EnumWindows(findWindowOfProcess, reinterpret_cast<LPARAM>(&data));
            if (data.hwnd)
                SetForegroundWindow(data.hwnd);
            Sleep(50);
            inject(mode, x, y);
            handled = targets;
        }
    }
    if (!finished)
        TerminateProcess(pi.hProcess, 1);
    WaitForSingleObject(pi.hProcess, 5000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    int wrong = 0;
    bool done = false;
    for (const Line &line : readLog(log)) {
        if (line.name == "done")
            done = true;
        if (line.name != "result")
            continue;
        const bool opened = line.rest.find(" opened ") != std::string::npos;
        const bool ok = opened == mode.expectOpen;
        if (!ok)
            ++wrong;
        std::printf("  %s  %s\n", ok ? "ok    " : "WRONG ", line.rest.c_str());
    }
    if (!done) {
        std::printf("  the app did not finish its script (see %ls)\n", log.c_str());
        return -1;
    }
    return wrong;
}

} // namespace

int wmain(int argc, wchar_t **argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    fs::path exe;
    fs::path work = fs::temp_directory_path() / L"duo-click-probe";
    std::wstring only;
    bool keepLogs = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--work" && i + 1 < argc)
            work = fs::absolute(argv[++i]);
        else if (arg == L"--only" && i + 1 < argc)
            only = argv[++i];
        else if (arg == L"--keep-logs")
            keepLogs = true;
        else if (exe.empty())
            exe = fs::absolute(arg);
    }
    if (exe.empty()) {
        std::fprintf(stderr, "usage: click-probe <path to duo.exe> [--work DIR] [--only MODE] "
                             "[--keep-logs]\n");
        return 2;
    }
    const fs::path folder = work / L"folder";
    fs::create_directories(folder / L"target" / L"inner");
    fs::create_directories(folder / L"another");
    std::ofstream(folder / L"file.txt") << "x";

    int failures = 0;
    for (const Mode &mode : kModes) {
        const std::string name = mode.name;
        if (!only.empty() && std::wstring(name.begin(), name.end()) != only)
            continue;
        const fs::path log = work / (std::wstring(name.begin(), name.end()) + L".log");
        const int wrong = runMode(exe, folder, log, mode);
        failures += wrong < 0 ? 1 : wrong;
        if (!keepLogs && wrong == 0) {
            std::error_code ignored;
            fs::remove(log, ignored);
        }
    }
    std::printf("\n%s\n", failures == 0 ? "all cases as expected" : "SOME CASES NOT AS EXPECTED");
    return failures == 0 ? 0 : 1;
}
