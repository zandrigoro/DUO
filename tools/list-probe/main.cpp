// list-probe: measures the file list of DUO with a large folder. See README.md for the method.

#include <windows.h>
#include <psapi.h>
#include <timeapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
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

bool createEmptyFile(const fs::path &path)
{
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    CloseHandle(file);
    return true;
}

bool createTestFolder(const fs::path &folder, int files, int folders)
{
    fs::create_directories(folder);
    for (int i = 0; i < folders; ++i) {
        if (!CreateDirectoryW((folder / (L"folder" + std::to_wstring(i))).c_str(), nullptr))
            return false;
    }
    for (int i = 0; i < files; ++i) {
        if (!createEmptyFile(folder / (L"file" + std::to_wstring(i) + L".txt")))
            return false;
    }
    return true;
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
    Memory memory;
    bool finished = false;
    DWORD exitCode = 0;
};

// Starts DUO with --left left --right right (and extraArgs) and DUO_LIST_PROBE=log. Measures
// memory at the "memory_point" event. With pinger: pings the UI thread during the whole run.
Run runApp(const fs::path &exe, const fs::path &left, const fs::path &right, const fs::path &log,
           Pinger *pinger, bool waitForEnd, const std::wstring &extraArgs = {})
{
    Run run;
    std::error_code ignored;
    fs::remove(log, ignored);
    SetEnvironmentVariableW(L"DUO_LIST_PROBE", log.c_str());

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring commandLine = L"\"" + exe.wstring() + L"\" --left \"" + left.wstring()
                               + L"\" --right \"" + right.wstring() + L"\"" + extraArgs;
    const std::wstring workDir = exe.parent_path().wstring();
    run.start = nowMicros();
    if (!CreateProcessW(exe.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        workDir.c_str(), &si, &pi)) {
        std::fprintf(stderr, "cannot start %ls (error %lu)\n", exe.c_str(), GetLastError());
        return run;
    }
    if (pinger)
        pinger->start(pi.dwProcessId);

    bool memoryTaken = false;
    const ULONGLONG deadline = GetTickCount64() + 120000;
    while (GetTickCount64() < deadline) {
        if (WaitForSingleObject(pi.hProcess, 10) == WAIT_OBJECT_0) {
            run.finished = true;
            break;
        }
        if (!memoryTaken) {
            const auto events = readLog(log);
            if (findEvent(events, "memory_point")) {
                run.memory = memoryOf(pi.hProcess);
                memoryTaken = true;
                if (!waitForEnd)
                    break;
            }
        }
    }
    if (!run.finished)
        TerminateProcess(pi.hProcess, 1);
    WaitForSingleObject(pi.hProcess, 5000);
    GetExitCodeProcess(pi.hProcess, &run.exitCode);
    if (pinger)
        pinger->stop();
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    run.events = readLog(log);
    return run;
}

double msBetween(long long from, long long to)
{
    return static_cast<double>(to - from) / 1000.0;
}

// Stalls are looked for from the start of a step until this long after its end, so that work
// Qt does later (a delayed layout, a queued update) is counted too.
constexpr long long kSettleMicros = 500000;

// Prints the results of one main run. Returns false when the app did not finish its script.
bool printRun(const char *title, const Run &run, Pinger &pinger, const fs::path &log)
{
    const auto &events = run.events;
    const LogEvent *firstRows = findEvent(events, "first_rows");
    const LogEvent *fullList = findEvent(events, "full_list");
    if (!firstRows || !fullList || !findEvent(events, "done")) {
        std::fprintf(stderr,
                     "%s: the app did not finish the script (first_rows %d, full_list %d, "
                     "done %d, app ended %d, exit code %lu; see %ls)\n",
                     title, firstRows != nullptr, fullList != nullptr,
                     findEvent(events, "done") != nullptr, run.finished, run.exitCode,
                     log.c_str());
        return false;
    }

    const LogEvent *mode = findEvent(events, "view_mode");
    std::printf("\n=== %s (left pane starts as: %s) ===\n", title,
                mode ? mode->rest.c_str() : "?");
    std::printf("objects listed: %s\n", fullList->rest.c_str());
    // With --enter the times are taken from the Enter press in the parent folder.
    const LogEvent *enter = findEvent(events, "enter_pressed");
    const long long from = enter ? enter->time : run.start;
    const char *fromName = enter ? "Enter" : "start";
    if (enter)
        std::printf("    Enter pressed in the parent: %.0f ms after start\n",
                    msBetween(run.start, enter->time));
    if (const LogEvent *installed = findEvent(events, "probe_installed"))
        std::printf("    reading started before:      %.0f ms after start\n",
                    msBetween(run.start, installed->time));
    if (const LogEvent *ready = findEvent(events, "list_ready"))
        std::printf("    rows read and prepared:      %.0f ms after start\n",
                    msBetween(run.start, ready->time));
    std::printf("(a) %s to first rows visible: %.0f ms\n", fromName, msBetween(from, firstRows->time));
    std::printf("(b) %s to full list visible:  %.0f ms\n", fromName, msBetween(from, fullList->time));
    std::printf("    window found by the probe:   %.0f ms after start\n",
                msBetween(run.start, pinger.windowFound()));
    std::printf("(c) longest UI-thread stall while reading (%s .. full list): %.1f ms\n",
                enter ? "Enter" : "window found",
                pinger.longest(enter ? enter->time : pinger.windowFound(), fullList->time));

    // Sorts and view mode switches: click to painted, and the longest stall from the click
    // until kSettleMicros after the paint.
    std::map<std::string, long long> begins;
    for (const LogEvent &event : events) {
        if (event.name == "sort_begin" || event.name == "switch_begin") {
            begins[event.rest] = event.time;
        } else if (event.name == "sort_end" || event.name == "switch_end") {
            std::istringstream in(event.rest);
            std::string label;
            std::string word;
            double ms = 0;
            double clickMs = 0;
            double paintMs = 0;
            in >> label >> ms >> word >> clickMs >> word >> paintMs;
            const bool sort = event.name == "sort_end";
            std::printf("    %s %-14s click to painted %6.1f ms (%s %5.1f, paint %5.1f); "
                        "longest stall %6.1f ms\n",
                        sort ? "sort  " : "switch", label.c_str(), ms, sort ? "sort " : "click",
                        clickMs, paintMs,
                        pinger.longest(begins[label], event.time + kSettleMicros));
        }
    }

    long long scrollBegin = 0;
    for (const LogEvent &event : events) {
        if (event.name == "scroll_begin") {
            scrollBegin = event.time;
        } else if (event.name == "scroll_end") {
            std::printf("(d) %s; longest stall %.1f ms\n", event.rest.c_str(),
                        pinger.longest(scrollBegin, event.time));
        }
    }

    std::printf("(e) memory with the list open: private %.1f MB, working set %.1f MB\n",
                run.memory.privateMb, run.memory.workingSetMb);
    return true;
}

// Task 015 (--refresh): DUO shows the test folder as a table; a click on its refresh button is
// timed; then 1,000 files are created in the folder from here, then deleted. For each step:
// the time from the last file to the list showing the right row count, the longest UI-thread
// stall from the first file until kSettleMicros after that, and the scroll position.
bool runRefreshProbe(const fs::path &exe, const fs::path &folder, const fs::path &empty,
                     const fs::path &log, int count)
{
    std::error_code ignored;
    fs::remove(log, ignored);
    SetEnvironmentVariableW(L"DUO_LIST_PROBE", log.c_str());
    SetEnvironmentVariableW(L"DUO_LIST_PROBE_REFRESH", L"1");
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring commandLine = L"\"" + exe.wstring() + L"\" --left \"" + folder.wstring()
                               + L"\" --right \"" + empty.wstring() + L"\"";
    const std::wstring workDir = exe.parent_path().wstring();
    const long long start = nowMicros();
    if (!CreateProcessW(exe.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        workDir.c_str(), &si, &pi)) {
        std::fprintf(stderr, "cannot start %ls (error %lu)\n", exe.c_str(), GetLastError());
        return false;
    }
    Pinger pinger;
    pinger.start(pi.dwProcessId);

    const auto waitFor = [&](const std::function<const LogEvent *(const std::vector<LogEvent> &)> &find,
                             LogEvent &found) {
        const ULONGLONG deadline = GetTickCount64() + 120000;
        while (GetTickCount64() < deadline) {
            if (WaitForSingleObject(pi.hProcess, 5) == WAIT_OBJECT_0)
                return false;
            const auto events = readLog(log);
            if (const LogEvent *event = find(events)) {
                found = *event;
                return true;
            }
        }
        return false;
    };
    const auto named = [](const char *name) {
        return [name](const std::vector<LogEvent> &events) { return findEvent(events, name); };
    };
    // The first "rows" event after `after` whose count is `rows`.
    const auto rowsAre = [](long long after, int rows) {
        return [after, rows](const std::vector<LogEvent> &events) -> const LogEvent * {
            for (const LogEvent &event : events) {
                if (event.name == "rows" && event.time > after
                    && std::atoi(event.rest.c_str()) == rows)
                    return &event;
            }
            return nullptr;
        };
    };

    bool ok = true;
    LogEvent fullList;
    LogEvent refreshEnd;
    LogEvent ready;
    LogEvent scroll;
    if (!waitFor(named("full_list"), fullList) || !waitFor(named("watch_ready"), ready)
        || !waitFor(named("refresh_end"), refreshEnd) || !waitFor(named("scroll_value"), scroll)) {
        std::fprintf(stderr, "refresh run: the app did not reach watch_ready (see %ls)\n",
                     log.c_str());
        ok = false;
    }
    if (ok) {
        const int base = std::atoi(fullList.rest.c_str());
        const LogEvent *begin = findEvent(readLog(log), "refresh_begin");
        std::printf("\n=== refresh (table view, %d objects) ===\n", base);
        std::printf("scroll position before: %s\n", scroll.rest.c_str());
        std::printf("(f) manual refresh: click to merged and painted: %s\n", refreshEnd.rest.c_str());
        std::printf("    longest stall from the click until 500 ms after: %.1f ms\n",
                    pinger.longest(begin ? begin->time : refreshEnd.time,
                                   refreshEnd.time + kSettleMicros));

        for (int phase = 0; phase < 2 && ok; ++phase) {
            const bool create = phase == 0;
            const long long first = nowMicros();
            for (int i = 0; i < count; ++i) {
                const fs::path path = folder / (L"probe-new-" + std::to_wstring(i) + L".txt");
                if (create)
                    createEmptyFile(path);
                else
                    DeleteFileW(path.c_str());
            }
            const long long last = nowMicros();
            LogEvent right;
            const int wanted = create ? base + count : base;
            if (!waitFor(rowsAre(first, wanted), right)) {
                std::fprintf(stderr, "refresh run: the list never showed %d rows\n", wanted);
                ok = false;
                break;
            }
            Sleep(static_cast<DWORD>(kSettleMicros / 1000) + 200);
            int reads = 0;
            for (const LogEvent &event : readLog(log)) {
                if (event.name == "rows" && event.time > first)
                    ++reads;
            }
            std::printf("(%s) %d files %s from outside in %.0f ms; last file to the list right: "
                        "%.0f ms; row changes shown: %d; longest stall %.1f ms; now: %s\n",
                        create ? "g" : "h", count, create ? "created" : "deleted",
                        msBetween(first, last), msBetween(last, right.time), reads,
                        pinger.longest(first, right.time + kSettleMicros), right.rest.c_str());
        }
    }
    TerminateProcess(pi.hProcess, 0);
    WaitForSingleObject(pi.hProcess, 5000);
    pinger.stop();
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    SetEnvironmentVariableW(L"DUO_LIST_PROBE_REFRESH", nullptr);
    std::printf("    (window found %.0f ms after start)\n", msBetween(start, pinger.windowFound()));
    return ok;
}

// Task 016 (--tabs N): DUO starts with N tabs in each pane (--tabs N): the test folder in the
// even tabs, its small parent folder in the odd ones. When the list is shown, DUO clicks tab 2
// and tab 1 in turn, 10 clicks. For each: click to the new tab's complete list painted, and
// the longest UI-thread stall from the click until kSettleMicros after.
bool runTabsProbe(const fs::path &exe, const fs::path &folder, const fs::path &empty,
                  const fs::path &log, int tabs)
{
    SetEnvironmentVariableW(L"DUO_LIST_PROBE_TABS", L"1");
    Pinger pinger;
    const Run run = runApp(exe, folder, empty, log, &pinger, true,
                           L" --tabs " + std::to_wstring(tabs));
    SetEnvironmentVariableW(L"DUO_LIST_PROBE_TABS", nullptr);
    if (!findEvent(run.events, "done")) {
        std::fprintf(stderr, "tabs run: the app did not finish the script (see %ls)\n", log.c_str());
        return false;
    }
    const LogEvent *fullList = findEvent(run.events, "full_list");
    std::printf("\n=== tab switching (%d tabs per pane, test folder: %s objects) ===\n", tabs,
                fullList ? fullList->rest.c_str() : "?");
    std::map<std::string, long long> begins;
    double worstStall = 0;
    for (const LogEvent &event : run.events) {
        if (event.name == "tab_switch_begin") {
            begins[event.rest] = event.time;
        } else if (event.name == "tab_switch_end") {
            std::istringstream in(event.rest);
            std::string label;
            std::string word;
            double ms = 0;
            double clickMs = 0;
            double paintMs = 0;
            int rows = 0;
            in >> label >> ms >> word >> clickMs >> word >> paintMs >> word >> rows;
            const double stall = pinger.longest(begins[label], event.time + kSettleMicros);
            worstStall = std::max(worstStall, stall);
            std::printf("    %-14s click to painted %7.1f ms (click %6.1f, then %6.1f); rows %6d; "
                        "longest stall %6.1f ms\n",
                        label.c_str(), ms, clickMs, paintMs, rows, stall);
        }
    }
    std::printf("longest stall over all switches: %.1f ms\n", worstStall);
    return true;
}

} // namespace

int wmain(int argc, wchar_t **argv)
{
    fs::path exe;
    fs::path folder;
    fs::path work = fs::temp_directory_path() / L"duo-list-probe";
    int files = 100000;
    int folders = 1000;
    bool keep = false;
    bool enter = false; // start in the parent folder and open the test folder with Enter
    bool allColumns = false; // the table run shows every column
    bool refresh = false; // task 015: the refresh and watching run only
    int tabs = 0;         // task 016: the tab switching run only, with this many tabs
    std::wstring only; // "table", "icons" or empty (both)
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        if (arg == L"--folder" && i + 1 < argc) {
            folder = fs::absolute(argv[++i]);
        } else if (arg == L"--files" && i + 1 < argc) {
            files = std::stoi(argv[++i]);
        } else if (arg == L"--folders" && i + 1 < argc) {
            folders = std::stoi(argv[++i]);
        } else if (arg == L"--work" && i + 1 < argc) {
            work = fs::absolute(argv[++i]);
        } else if (arg == L"--only" && i + 1 < argc) {
            only = argv[++i];
        } else if (arg == L"--all-columns") {
            allColumns = true;
        } else if (arg == L"--enter") {
            enter = true;
        } else if (arg == L"--refresh") {
            refresh = true;
        } else if (arg == L"--tabs" && i + 1 < argc) {
            tabs = std::stoi(argv[++i]);
        } else if (arg == L"--keep") {
            keep = true;
        } else if (exe.empty()) {
            exe = fs::absolute(arg);
        }
    }
    if (exe.empty()) {
        std::fprintf(stderr, "usage: list-probe <path to duo.exe> [--files N] [--folders N] "
                             "[--work DIR] [--folder DIR] [--keep] [--only table|icons] "
                             "[--all-columns] [--enter] [--refresh]\n");
        return 2;
    }

    timeBeginPeriod(1);
    fs::create_directories(work);
    const fs::path empty = work / L"empty";
    fs::create_directories(empty);
    const fs::path log = work / L"duo-list.log";

    // The test folder: given (kept), or made now (deleted at the end unless --keep).
    const bool made = folder.empty();
    if (made) {
        folder = work / L"folder";
        std::error_code ignored;
        fs::remove_all(folder, ignored);
        std::printf("creating %d files and %d folders in %ls ...\n", files, folders,
                    folder.c_str());
        const long long t = nowMicros();
        if (!createTestFolder(folder, files, folders)) {
            std::fprintf(stderr, "cannot create the test folder (error %lu)\n", GetLastError());
            return 1;
        }
        std::printf("created in %.1f s\n", msBetween(t, nowMicros()) / 1000.0);
    }

    if (refresh || tabs > 0) {
        const bool ok = refresh ? runRefreshProbe(exe, folder, empty, log, 1000)
                                : runTabsProbe(exe, folder, empty, log, tabs);
        if (made && !keep) {
            std::error_code error;
            fs::remove_all(folder, error);
        }
        timeEndPeriod(1);
        return ok ? 0 : 1;
    }

    // Baseline: the same app with an empty folder in both panes (memory only).
    const Run baseline = runApp(exe, empty, empty, log, nullptr, false);
    // Main runs: the left pane starts as a table, then as icons (--left-view icons).
    // With --enter it starts in the parent folder and DUO opens the test folder with Enter.
    const fs::path start = enter ? folder.parent_path() : folder;
    if (enter)
        SetEnvironmentVariableW(L"DUO_LIST_PROBE_ENTER", folder.filename().c_str());
    bool ok = true;
    if (only != L"icons") {
        Pinger pinger;
        const Run run = runApp(exe, start, empty, log, &pinger, true,
                               allColumns ? L" --all-columns" : L"");
        ok = printRun(allColumns ? "table view, all columns" : "table view", run, pinger, log)
             && ok;
    }
    if (only != L"table") {
        Pinger pinger;
        const Run run = runApp(exe, start, empty, log, &pinger, true, L" --left-view icons");
        ok = printRun("icon view", run, pinger, log) && ok;
    }
    SetEnvironmentVariableW(L"DUO_LIST_PROBE_ENTER", nullptr);
    std::printf("\nbaseline (empty folders): private %.1f MB, working set %.1f MB\n",
                baseline.memory.privateMb, baseline.memory.workingSetMb);

    if (made && !keep) {
        std::error_code error;
        fs::remove_all(folder, error);
        std::printf("\ntest folder %s\n", error ? "NOT deleted" : "deleted");
    }
    timeEndPeriod(1);
    return ok ? 0 : 1;
}
