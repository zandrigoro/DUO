// click-probe (Windows only, task 013-fix-1): injects double-clicks the way programmable mouse
// software does (SendInput, two left clicks with 0 ms or a few ms between them, with or
// without a middle-button click) over the folder targets DUO's click probe publishes
// (src/app/click_probe.cpp), and prints whether each target folder was opened.
// Task 016-fix-1: the popup modes click a folder in the drop-down of an address segment and a
// segment in the « menu, plainly, with Ctrl, Ctrl+Shift and the middle button (Ctrl and Shift
// held down with SendInput too), and check where the folder opened (current tab or new tab);
// and a tab in the "All tabs" list (a left click there only switches to the tab, the middle
// button does nothing).
// Task 018: the popup modes also click places in the history journal (▾ at the address, left
// and right pane), and the "address-typing" mode types into the address field with real keys
// (Ctrl+L, a part of a visited path, ↓, Enter; then a typed existing path and Enter).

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

struct PopupMode
{
    const char *name;
    bool ctrl;
    bool shift;
    bool middle;        // the middle button, else the left one
    const char *expect; // where the folder must open: current, behind1 (new tab), front
    // Task 016-fix-2: a click that opens a tab behind keeps the popup open. Then a second
    // folder is clicked in the same open popup, and the popup is closed with "esc" (the Esc
    // key) or "outside" (a plain left click on the tab row). nullptr: the popup closes.
    const wchar_t *closeBy;
};

const PopupMode kPopupModes[] = {
    {"popup-click", false, false, false, "current", nullptr},
    {"popup-ctrl-click", true, false, false, "behind1", L"esc"},
    {"popup-ctrl-shift-click", true, true, false, "front", nullptr},
    {"popup-middle", false, false, true, "behind1", L"outside"},
    {"popup-shift-middle", false, true, true, "front", nullptr},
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

INPUT keyInput(WORD key, bool up)
{
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = key;
    // The scan code too: DUO binds its shortcuts to physical keys.
    input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(key, MAPVK_VK_TO_VSC));
    input.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    if (key == VK_UP || key == VK_DOWN || key == VK_LEFT || key == VK_RIGHT)
        input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    return input;
}

void pressKey(WORD key)
{
    INPUT both[] = {keyInput(key, false), keyInput(key, true)};
    SendInput(2, both, sizeof(INPUT));
    Sleep(60);
}

// "ctrl-l", "down", "enter", or "text <characters>" (UTF-8).
void injectKeys(const std::string &what)
{
    if (what == "ctrl-l") {
        INPUT keys[] = {keyInput(VK_CONTROL, false), keyInput('L', false), keyInput('L', true),
                        keyInput(VK_CONTROL, true)};
        SendInput(4, keys, sizeof(INPUT));
        Sleep(150);
    } else if (what == "down") {
        pressKey(VK_DOWN);
    } else if (what == "enter") {
        pressKey(VK_RETURN);
    } else if (what.rfind("text ", 0) == 0) {
        const std::string text = what.substr(5);
        const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                             nullptr, 0);
        std::wstring wide(static_cast<std::size_t>(size), L' ');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
        for (const wchar_t c : wide) {
            INPUT chars[2]{};
            for (int i = 0; i < 2; ++i) {
                chars[i].type = INPUT_KEYBOARD;
                chars[i].ki.wScan = static_cast<WORD>(c);
                chars[i].ki.dwFlags = KEYEVENTF_UNICODE | (i == 1 ? KEYEVENTF_KEYUP : 0);
            }
            SendInput(2, chars, sizeof(INPUT));
            Sleep(30);
        }
        Sleep(100);
    }
}

void injectPopup(const PopupMode &mode, int x, int y)
{
    SetCursorPos(x, y);
    Sleep(80);
    std::vector<WORD> keys;
    if (mode.ctrl)
        keys.push_back(VK_CONTROL);
    if (mode.shift)
        keys.push_back(VK_SHIFT);
    for (WORD key : keys) {
        INPUT down = keyInput(key, false);
        SendInput(1, &down, sizeof(INPUT));
    }
    Sleep(40);
    INPUT click[] = {mouseInput(mode.middle ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_LEFTDOWN),
                     mouseInput(mode.middle ? MOUSEEVENTF_MIDDLEUP : MOUSEEVENTF_LEFTUP)};
    SendInput(1, &click[0], sizeof(INPUT));
    Sleep(40);
    SendInput(1, &click[1], sizeof(INPUT));
    Sleep(40);
    for (auto key = keys.rbegin(); key != keys.rend(); ++key) {
        INPUT up = keyInput(*key, true);
        SendInput(1, &up, sizeof(INPUT));
    }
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

// Runs DUO once with the click probe: `inject` clicks each published target, `isExpected`
// judges each result line. Returns the number of cases whose result was not the expected one
// (-1 when the run did not finish).
template <typename Inject, typename IsExpected>
int runDuo(const fs::path &exe, const fs::path &work, const fs::path &log, const char *name,
           const wchar_t *popups, Inject inject, IsExpected isExpected)
{
    std::error_code ignored;
    fs::remove(log, ignored);
    SetEnvironmentVariableW(L"DUO_CLICK_PROBE", log.c_str());
    SetEnvironmentVariableW(L"DUO_CLICK_PROBE_POPUPS", popups);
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

    std::printf("\n=== %s ===\n", name);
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
        // "target <case> x y": a click of the mode; "plain <case> x y": a plain left click;
        // "key <case>": the Esc key; "keys <step> <what>": keys typed (injectKeys).
        for (const Line &line : lines) {
            if (line.name != "target" && line.name != "plain" && line.name != "key"
                && line.name != "keys")
                continue;
            if (++targets <= handled)
                continue;
            std::istringstream in(line.rest);
            std::string caseName;
            int x = 0;
            int y = 0;
            in >> caseName >> x >> y;
            FindWindowData data{pi.dwProcessId, nullptr};
            EnumWindows(findWindowOfProcess, reinterpret_cast<LPARAM>(&data));
            // Not while a popup is open: that would take the focus from it (and close it).
            if (data.hwnd && line.name == "target" && caseName.find("-second") == std::string::npos)
                SetForegroundWindow(data.hwnd);
            Sleep(50);
            if (line.name == "keys") {
                // "<step> <what>": what follows the step name (not "x y").
                const std::size_t space = line.rest.find(' ');
                const std::string what =
                    space == std::string::npos ? std::string() : line.rest.substr(space + 1);
                if (data.hwnd)
                    SetForegroundWindow(data.hwnd);
                injectKeys(what);
            } else if (line.name == "target") {
                inject(x, y);
            } else if (line.name == "plain") {
                SetCursorPos(x, y);
                Sleep(80);
                INPUT click[] = {mouseInput(MOUSEEVENTF_LEFTDOWN), mouseInput(MOUSEEVENTF_LEFTUP)};
                SendInput(2, click, sizeof(INPUT));
            } else {
                INPUT esc[] = {keyInput(VK_ESCAPE, false), keyInput(VK_ESCAPE, true)};
                SendInput(2, esc, sizeof(INPUT));
            }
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
        const bool ok = isExpected(line.rest);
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

int runMode(const fs::path &exe, const fs::path &work, const fs::path &log, const Mode &mode)
{
    return runDuo(
        exe, work, log, mode.name, nullptr, [&](int x, int y) { inject(mode, x, y); },
        [&](const std::string &rest) {
            return (rest.find(" opened ") != std::string::npos) == mode.expectOpen;
        });
}

// A popup result line: "<case> <where> popup <open|closed> expected <path>".
int runPopupMode(const fs::path &exe, const fs::path &work, const fs::path &log,
                 const PopupMode &mode)
{
    return runDuo(
        exe, work, log, mode.name, mode.closeBy ? mode.closeBy : L"1",
        [&](int x, int y) { injectPopup(mode, x, y); },
        [&](const std::string &rest) {
            std::istringstream in(rest);
            std::string name, where, popup, state;
            in >> name >> where >> popup >> state;
            const auto endsWith = [&](const char *end) {
                const std::string tail = end;
                return name.size() > tail.size()
                       && name.compare(name.size() - tail.size(), tail.size(), tail) == 0;
            };
            // In the "All tabs" list a left click (with or without Ctrl, Shift) only switches
            // to the tab; the middle button does nothing there (as before 016-fix-1).
            if (name.rfind("alltabs", 0) == 0) {
                if (mode.middle)
                    return where == "nothing";
                return where == "switched" && popup == "popup" && state == "closed";
            }
            if (mode.closeBy) {
                // A tab behind keeps the popup open: the first folder, then a second one from
                // the same open popup; then Esc or a click outside closes it and does nothing
                // else (still the same two tabs behind, the same tab active).
                if (endsWith("-second"))
                    return where == "behind2" && state == "open";
                if (endsWith("-close"))
                    return where == "behind2" && state == "closed";
                return where == mode.expect && state == "open";
            }
            return where == mode.expect && popup == "popup" && state == "closed";
        });
}

// The address typing script (task 018). Result lines: "typing-list listed first target focus
// field", "typing-down-enter went folder ...", "typing-typed-path went folder ... list closed".
int runTypingMode(const fs::path &exe, const fs::path &work, const fs::path &log)
{
    return runDuo(
        exe, work, log, "address-typing", L"typing", [](int, int) {},
        [](const std::string &rest) {
            std::istringstream in(rest);
            std::string name, outcome;
            in >> name >> outcome;
            if (name == "typing-list")
                return outcome == "listed" && rest.find(" first target ") != std::string::npos
                       && rest.find(" focus field") != std::string::npos;
            if (name == "typing-typed-path")
                return outcome == "went" && rest.find(" list closed") != std::string::npos;
            return outcome == "went";
        });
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
    fs::create_directories(folder / L"third"); // the second folder from one open drop-down
    fs::path deep = folder / L"target" / L"inner"; // the « cases: long names hide the first segments
    for (int i = 1; i <= 4; ++i)
        deep /= L"long-name-to-hide-segments-" + std::to_wstring(i);
    fs::create_directories(deep);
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
    for (const PopupMode &mode : kPopupModes) {
        const std::string name = mode.name;
        if (!only.empty() && std::wstring(name.begin(), name.end()) != only)
            continue;
        const fs::path log = work / (std::wstring(name.begin(), name.end()) + L".log");
        const int wrong = runPopupMode(exe, folder, log, mode);
        failures += wrong < 0 ? 1 : wrong;
        if (!keepLogs && wrong == 0) {
            std::error_code ignored;
            fs::remove(log, ignored);
        }
    }
    if (only.empty() || only == L"address-typing") {
        const fs::path log = work / L"address-typing.log";
        const int wrong = runTypingMode(exe, folder, log);
        failures += wrong < 0 ? 1 : wrong;
        if (!keepLogs && wrong == 0) {
            std::error_code ignored;
            fs::remove(log, ignored);
        }
    }
    std::printf("\n%s\n", failures == 0 ? "all cases as expected" : "SOME CASES NOT AS EXPECTED");
    return failures == 0 ? 0 : 1;
}
