// tree-probe: measures the folder tree of DUO. See README.md for the method.

#include <windows.h>
#include <psapi.h>
#include <timeapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

long long nowMicros()
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::microseconds>(now).count();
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

// One round trip of a message to the app's UI thread: how long the thread did not answer.
struct Ping
{
    long long start = 0; // wall clock, microseconds
    double ms = 0;
};

class Pinger
{
public:
    void start(DWORD pid)
    {
        m_thread = std::thread([this, pid] { run(pid); });
    }
    void stop()
    {
        m_stop = true;
        if (m_thread.joinable())
            m_thread.join();
    }
    long long windowFound() const { return m_windowFound; }

    // Longest round trip of the pings that overlap [from, to].
    double longest(long long from, long long to)
    {
        std::lock_guard lock(m_mutex);
        double result = 0;
        for (const Ping &ping : m_pings) {
            const long long end = ping.start + static_cast<long long>(ping.ms * 1000);
            if (end >= from && ping.start <= to)
                result = std::max(result, ping.ms);
        }
        return result;
    }

private:
    void run(DWORD pid)
    {
        FindWindowData data{pid, nullptr};
        while (!m_stop && !data.hwnd) {
            EnumWindows(findWindowOfProcess, reinterpret_cast<LPARAM>(&data));
            if (!data.hwnd)
                Sleep(1);
        }
        m_windowFound = nowMicros();
        while (!m_stop) {
            Ping ping;
            ping.start = nowMicros();
            DWORD_PTR ignored = 0;
            if (!SendMessageTimeoutW(data.hwnd, WM_NULL, 0, 0, SMTO_NORMAL, 10000, &ignored))
                break; // window gone
            ping.ms = static_cast<double>(nowMicros() - ping.start) / 1000.0;
            {
                std::lock_guard lock(m_mutex);
                m_pings.push_back(ping);
            }
            Sleep(1);
        }
    }

    std::thread m_thread;
    std::atomic<bool> m_stop = false;
    std::atomic<long long> m_windowFound = 0;
    std::mutex m_mutex;
    std::vector<Ping> m_pings;
};

struct LogEvent
{
    std::string name;
    long long time = 0;
    std::string rest;
};

std::vector<LogEvent> readLog(const fs::path &path)
{
    std::vector<LogEvent> events;
    std::ifstream file(path);
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream in(line);
        LogEvent event;
        in >> event.name >> event.time;
        std::getline(in, event.rest);
        if (!event.rest.empty() && event.rest[0] == ' ')
            event.rest.erase(0, 1);
        events.push_back(event);
    }
    return events;
}

const LogEvent *findEvent(const std::vector<LogEvent> &events, const std::string &name)
{
    for (const LogEvent &event : events) {
        if (event.name == name)
            return &event;
    }
    return nullptr;
}

struct Memory
{
    double privateMb = 0;
    double workingSetMb = 0;
};

Memory memoryOf(HANDLE process)
{
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    Memory memory;
    if (GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
                             sizeof(counters))) {
        memory.privateMb = static_cast<double>(counters.PrivateUsage) / (1024.0 * 1024.0);
        memory.workingSetMb = static_cast<double>(counters.WorkingSetSize) / (1024.0 * 1024.0);
    }
    return memory;
}


struct Run
{
    long long start = 0;
    std::vector<LogEvent> events;
    Memory before;
    Memory after;
    bool finished = false;
    DWORD exitCode = 0;
};

// Starts DUO with --tree --left left --right right, DUO_TREE_PROBE=log and
// DUO_TREE_PROBE_EXPAND=expand (may be empty). Measures memory at "memory_before" and
// "memory_after", pings the UI thread during the whole run.
// With dropDown: DUO_TREE_PROBE_DROPDOWN=1 (the drop-down script, task 014) instead.
Run runApp(const fs::path &exe, const fs::path &left, const fs::path &right, const fs::path &log,
           const fs::path &expand, Pinger &pinger, bool dropDown = false)
{
    Run run;
    std::error_code ignored;
    fs::remove(log, ignored);
    SetEnvironmentVariableW(L"DUO_TREE_PROBE", log.c_str());
    SetEnvironmentVariableW(L"DUO_TREE_PROBE_EXPAND", expand.empty() ? nullptr : expand.c_str());
    SetEnvironmentVariableW(L"DUO_TREE_PROBE_DROPDOWN", dropDown ? L"1" : nullptr);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring commandLine = L"\"" + exe.wstring() + L"\" --tree --left \"" + left.wstring()
                               + L"\" --right \"" + right.wstring() + L"\"";
    const std::wstring workDir = exe.parent_path().wstring();
    run.start = nowMicros();
    if (!CreateProcessW(exe.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        workDir.c_str(), &si, &pi)) {
        std::fprintf(stderr, "cannot start %ls (error %lu)\n", exe.c_str(), GetLastError());
        return run;
    }
    pinger.start(pi.dwProcessId);

    bool beforeTaken = false;
    bool afterTaken = false;
    const ULONGLONG deadline = GetTickCount64() + 120000;
    while (GetTickCount64() < deadline) {
        if (WaitForSingleObject(pi.hProcess, 10) == WAIT_OBJECT_0) {
            run.finished = true;
            break;
        }
        if (!beforeTaken || !afterTaken) {
            const auto events = readLog(log);
            if (!beforeTaken && findEvent(events, "memory_before")) {
                run.before = memoryOf(pi.hProcess);
                beforeTaken = true;
            }
            if (!afterTaken && findEvent(events, "memory_after")) {
                run.after = memoryOf(pi.hProcess);
                afterTaken = true;
            }
        }
    }
    if (!run.finished)
        TerminateProcess(pi.hProcess, 1);
    WaitForSingleObject(pi.hProcess, 5000);
    GetExitCodeProcess(pi.hProcess, &run.exitCode);
    pinger.stop();
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    run.events = readLog(log);
    return run;
}

double msBetween(long long from, long long to)
{
    return static_cast<double>(to - from) / 1000.0;
}

// Stalls are looked for until this long after a step ends (delayed layouts, queued updates).
constexpr long long kSettleMicros = 500000;

bool printFollow(const char *title, const Run &run, Pinger &pinger, const fs::path &log)
{
    const LogEvent *roots = findEvent(run.events, "roots_ready");
    const LogEvent *followed = findEvent(run.events, "follow_done");
    if (!roots || !followed) {
        std::fprintf(stderr, "%s: no follow_done (app ended %d, exit code %lu; see %ls)\n", title,
                     run.finished, run.exitCode, log.c_str());
        return false;
    }
    std::printf("\n=== %s ===\n", title);
    std::printf("    window found:              %.0f ms after start\n",
                msBetween(run.start, pinger.windowFound()));
    std::printf("    roots ready (follow starts): %.0f ms after start\n", msBetween(run.start, roots->time));
    std::printf("    followed and painted:      %.0f ms after start (%.0f ms after roots)\n",
                msBetween(run.start, followed->time), msBetween(roots->time, followed->time));
    std::printf("    longest UI stall, roots ready .. followed + 0.5 s: %.1f ms\n",
                pinger.longest(roots->time, followed->time + kSettleMicros));
    std::printf("    longest UI stall, window found .. followed + 0.5 s: %.1f ms\n",
                pinger.longest(pinger.windowFound(), followed->time + kSettleMicros));
    return true;
}

bool printExpand(const Run &run, Pinger &pinger, const fs::path &log)
{
    const LogEvent *begin = findEvent(run.events, "expand_begin");
    const LogEvent *read = findEvent(run.events, "children_read");
    const LogEvent *shown = findEvent(run.events, "children_shown");
    const LogEvent *scrollBegin = findEvent(run.events, "scroll_begin");
    const LogEvent *scrollEnd = findEvent(run.events, "scroll_end");
    if (!begin || !read || !shown || !scrollBegin || !scrollEnd || !findEvent(run.events, "done")) {
        std::fprintf(stderr, "expand: the app did not finish the script (app ended %d, exit code %lu; see %ls)\n",
                     run.finished, run.exitCode, log.c_str());
        return false;
    }
    std::printf("\n=== expand a folder with many subfolders ===\n");
    std::printf("    children in the model:     %s\n", read->rest.c_str());
    std::printf("(a) expand to children read:  %.1f ms\n", msBetween(begin->time, read->time));
    std::printf("(b) expand to children shown: %.1f ms\n", msBetween(begin->time, shown->time));
    std::printf("(c) longest UI stall, expand .. shown + 0.5 s: %.1f ms\n",
                pinger.longest(begin->time, shown->time + kSettleMicros));
    std::printf("(d) memory before: private %.1f MB, working set %.1f MB\n", run.before.privateMb,
                run.before.workingSetMb);
    std::printf("    memory after:  private %.1f MB, working set %.1f MB (added %.1f / %.1f MB)\n",
                run.after.privateMb, run.after.workingSetMb, run.after.privateMb - run.before.privateMb,
                run.after.workingSetMb - run.before.workingSetMb);
    std::printf("(e) %s; longest stall %.1f ms\n", scrollEnd->rest.c_str(),
                pinger.longest(scrollBegin->time, scrollEnd->time));
    return true;
}

// Task 014: the drop-down of an address segment whose folder has many subfolders.
bool printDropDown(const Run &run, Pinger &pinger, const fs::path &log)
{
    const LogEvent *click = findEvent(run.events, "dropdown_click");
    const LogEvent *shown = findEvent(run.events, "dropdown_shown");
    if (!click || !shown || !findEvent(run.events, "done")) {
        std::fprintf(stderr, "drop-down: the app did not finish the script (app ended %d, exit code %lu; see %ls)\n",
                     run.finished, run.exitCode, log.c_str());
        return false;
    }
    std::printf("\n=== drop-down of a segment with many subfolders ===\n");
    std::printf("    rows, search field:        %s\n", shown->rest.c_str());
    std::printf("(f) click to list shown:      %.1f ms\n", msBetween(click->time, shown->time));
    std::printf("(g) longest UI stall, click .. shown + 0.5 s: %.1f ms\n",
                pinger.longest(click->time, shown->time + kSettleMicros));
    bool ok = true;
    for (int step = 1; step <= 3; ++step) {
        const std::string n = std::to_string(step);
        const LogEvent *key = findEvent(run.events, "filter_key_" + n);
        const LogEvent *filtered = findEvent(run.events, "filter_shown_" + n);
        if (!key || !filtered) {
            std::fprintf(stderr, "drop-down: no filter step %d (see %ls)\n", step, log.c_str());
            ok = false;
            continue;
        }
        // The next key comes 0.7 s after the paint: 0.5 s after it is still this step.
        std::printf("(h) filter letter %d (\"%s\", %s rows): key to list updated %.1f ms, "
                    "longest stall key .. updated + 0.5 s: %.1f ms\n",
                    step, key->rest.c_str(), filtered->rest.c_str(),
                    msBetween(key->time, filtered->time),
                    pinger.longest(key->time, filtered->time + kSettleMicros));
    }
    return ok;
}

bool createFolders(const fs::path &parent, int count)
{
    fs::create_directories(parent);
    for (int i = 0; i < count; ++i) {
        if (!CreateDirectoryW((parent / (L"folder" + std::to_wstring(i))).c_str(), nullptr))
            return false;
    }
    return true;
}

int run(int argc, wchar_t **argv)
{
    fs::path exe;
    fs::path work = fs::temp_directory_path() / L"duo-tree-probe";
    int folders = 10000;
    int depth = 30;
    bool keep = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--folders" && i + 1 < argc) {
            folders = std::stoi(argv[++i]);
        } else if (arg == L"--depth" && i + 1 < argc) {
            depth = std::stoi(argv[++i]);
        } else if (arg == L"--work" && i + 1 < argc) {
            work = fs::absolute(argv[++i]);
        } else if (arg == L"--keep") {
            keep = true;
        } else if (exe.empty()) {
            exe = fs::absolute(arg);
        }
    }
    if (exe.empty()) {
        std::fprintf(stderr, "usage: tree-probe <path to duo.exe> [--folders N] [--depth N] "
                             "[--work DIR] [--keep]\n");
        return 2;
    }

    timeBeginPeriod(1);
    std::error_code ignored;
    fs::remove_all(work, ignored);
    const fs::path empty = work / L"empty";
    const fs::path parent = work / L"tree";
    const fs::path big = parent / L"big";
    fs::create_directories(empty);
    std::printf("creating %d folders in %ls and a chain %d levels deep ...\n", folders, big.c_str(), depth);
    if (!createFolders(big, folders)) {
        std::fprintf(stderr, "cannot create the test folders (error %lu)\n", GetLastError());
        return 1;
    }
    fs::create_directories(parent / L"small" / L"a");
    fs::path deep = work / L"deep";
    for (int i = 0; i < depth; ++i) {
        deep /= L"d" + std::to_wstring(i);
        fs::create_directories(deep.parent_path() / (L"s" + std::to_wstring(i)));
    }
    fs::create_directories(deep);
    const fs::path expandLog = work / L"expand.log";
    const fs::path followLog = work / L"follow.log";

    bool ok = true;
    {
        Pinger pinger;
        const Run run = runApp(exe, parent, empty, expandLog, big, pinger);
        ok = printFollow("start with the tree shown (start folder in the work folder)", run, pinger, expandLog) && ok;
        ok = printExpand(run, pinger, expandLog) && ok;
    }
    {
        Pinger pinger;
        const Run run = runApp(exe, deep, empty, followLog, {}, pinger);
        ok = printFollow("follow a folder 30 levels below the work folder", run, pinger, followLog) && ok;
    }
    {
        Pinger pinger;
        const fs::path dropDownLog = work / L"dropdown.log";
        const Run run = runApp(exe, big, empty, dropDownLog, {}, pinger, true);
        ok = printFollow("start in the folder with many subfolders", run, pinger, dropDownLog) && ok;
        ok = printDropDown(run, pinger, dropDownLog) && ok;
    }

    if (!keep) {
        std::error_code error;
        fs::remove_all(work, error);
        std::printf("\ntest folders %s\n", error ? "NOT deleted" : "deleted");
    }
    timeEndPeriod(1);
    return ok ? 0 : 1;
}

} // namespace

int wmain(int argc, wchar_t **argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    try {
        return run(argc, argv);
    } catch (const std::exception &error) {
        std::fprintf(stderr, "error: %s\n", error.what());
        return 1;
    }
}
