// resize-probe: measures how closely the window content follows the window frame
// while the user drags a window edge on Windows. See README.md for the method.

#include <windows.h>

#include <dwmapi.h>
#include <mmsystem.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

// ---------------------------------------------------------------- settings

struct Options
{
    std::wstring exe;
    fs::path out = L"resize-probe-out";
    int runs = 3;
    int distance = 300;  // px the edge travels out (and then back)
    int intervalMs = 8;  // time between two mouse moves
    int captureMs = 30;  // time between two screen captures
    int tolerance = 3;   // px; a capture is "mismatched" above this
    std::vector<int> steps = {2, 10, 25};
    bool maximize = false; // --maximize: measure the first and second maximize instead
    bool start = false;    // --start: look for dark captures while the app starts (task 017)
    int starts = 5;        // --starts: fresh app starts per maximize method
    int watchMs = 1000;    // how long captures are taken after a maximize
    int delayMs = 1000;    // --delay: wait between the window appearing and the first maximize
    std::wstring appArgs;  // --app-args: extra command line for the app (e.g. --left DIR)
    std::wstring screen = L"builtin"; // --screen builtin|primary|N (task 033)
};

// The screen the probe works on, in physical pixels of the virtual desktop: the laptop's own
// (built-in) screen unless --screen says otherwise (WORKFLOW rule, task 033).
RECT g_screen{};

void pumpFor(int ms);

// Puts the window on that screen, topmost: 500,60 from its corner, or in the middle with room for
// `distance` px (and a margin) on both sides on a small screen (a laptop), where it may be made
// narrower and lower for that. First moved there: on a screen with another scale its size changes.
void placeWindow(HWND window, int distance)
{
    SetWindowPos(window, HWND_TOPMOST, g_screen.left + 40, g_screen.top + 60, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    pumpFor(300);
    RECT rect{};
    GetWindowRect(window, &rect);
    const LONG screenW = g_screen.right - g_screen.left;
    const LONG screenH = g_screen.bottom - g_screen.top;
    const LONG width = std::min(rect.right - rect.left, screenW - 2 * (distance + 80L));
    const LONG height = std::min(rect.bottom - rect.top, screenH - 120L);
    const LONG x = g_screen.left + std::clamp((screenW - width) / 2, 0L, 500L);
    SetWindowPos(window, HWND_TOPMOST, x, g_screen.top + 60, width, height, SWP_SHOWWINDOW);
    pumpFor(300);
}
constexpr int kCaptionRow = 12;     // px below the frame top, inside the title bar
constexpr int kTemplateWidth = 120; // px of the top row used for matching
constexpr int kTemplateInset = 8;   // px between the frame and the template
constexpr int kBandRows = 9;        // rows of the top row used for matching
constexpr double kGarbledCost = 30.0; // mean grey difference of a failed match

// ---------------------------------------------------------------- pixels

struct Image
{
    int width = 0;
    int height = 0;
    std::vector<std::uint32_t> pixels; // 0x00RRGGBB, top row first

    std::uint32_t at(int x, int y) const
    {
        return pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(width)
                      + static_cast<std::size_t>(x)];
    }
};

int red(std::uint32_t p) { return static_cast<int>((p >> 16) & 0xFF); }
int green(std::uint32_t p) { return static_cast<int>((p >> 8) & 0xFF); }
int blue(std::uint32_t p) { return static_cast<int>(p & 0xFF); }
int grey(std::uint32_t p) { return (red(p) * 30 + green(p) * 59 + blue(p) * 11) / 100; }

// The magenta backdrop behind the window, also where the window shadow darkens it.
bool isBackdrop(std::uint32_t p)
{
    const int r = red(p);
    const int g = green(p);
    const int b = blue(p);
    return r - g > 40 && b - g > 40 && std::abs(r - b) < 40;
}

class ScreenGrabber
{
public:
    explicit ScreenGrabber(RECT area)
        : m_area(area)
        , m_width(area.right - area.left)
        , m_height(area.bottom - area.top)
    {
        m_screen = GetDC(nullptr);
        m_memory = CreateCompatibleDC(m_screen);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = m_width;
        info.bmiHeader.biHeight = -m_height; // top-down
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        m_bitmap = CreateDIBSection(m_memory, &info, DIB_RGB_COLORS, &m_bits, nullptr, 0);
        m_old = SelectObject(m_memory, m_bitmap);
    }

    ~ScreenGrabber()
    {
        SelectObject(m_memory, m_old);
        DeleteObject(m_bitmap);
        DeleteDC(m_memory);
        ReleaseDC(nullptr, m_screen);
    }

    ScreenGrabber(const ScreenGrabber&) = delete;
    ScreenGrabber& operator=(const ScreenGrabber&) = delete;

    Image grab()
    {
        BitBlt(m_memory, 0, 0, m_width, m_height, m_screen, m_area.left, m_area.top, SRCCOPY);
        GdiFlush();
        Image image;
        image.width = m_width;
        image.height = m_height;
        const auto* source = static_cast<const std::uint32_t*>(m_bits);
        image.pixels.assign(source, source + static_cast<std::size_t>(m_width) * m_height);
        for (auto& p : image.pixels) {
            p &= 0x00FFFFFFu;
        }
        return image;
    }

private:
    RECT m_area;
    int m_width;
    int m_height;
    HDC m_screen = nullptr;
    HDC m_memory = nullptr;
    HBITMAP m_bitmap = nullptr;
    HGDIOBJ m_old = nullptr;
    void* m_bits = nullptr;
};

void saveBmp(const Image& image, const fs::path& path)
{
    BITMAPFILEHEADER file{};
    BITMAPINFOHEADER info{};
    info.biSize = sizeof(info);
    info.biWidth = image.width;
    info.biHeight = -image.height;
    info.biPlanes = 1;
    info.biBitCount = 32;
    info.biCompression = BI_RGB;
    const auto dataSize = static_cast<DWORD>(image.pixels.size() * 4);
    file.bfType = 0x4D42; // "BM"
    file.bfOffBits = sizeof(file) + sizeof(info);
    file.bfSize = file.bfOffBits + dataSize;
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(&file), sizeof(file));
    stream.write(reinterpret_cast<const char*>(&info), sizeof(info));
    stream.write(reinterpret_cast<const char*>(image.pixels.data()), dataSize);
}

// ---------------------------------------------------------------- analysis

struct Template
{
    int top = 0;
    int rows = 0;
    int cols = 0;
    std::vector<int> grey;
};

Template cutTemplate(const Image& image, int left, int top, int cols, int rows)
{
    Template t{top, rows, cols, {}};
    t.grey.reserve(static_cast<std::size_t>(rows) * cols);
    for (int y = top; y < top + rows; ++y) {
        for (int x = left; x < left + cols; ++x) {
            t.grey.push_back(grey(image.at(x, y)));
        }
    }
    return t;
}

struct Match
{
    int x = -1;
    double cost = 1e9; // mean absolute grey difference
};

// Best horizontal position of the template between xFrom and xTo (inclusive left edges).
Match findTemplate(const Image& image, const Template& t, int xFrom, int xTo)
{
    Match best;
    long long bestSum = (1LL << 62);
    xFrom = std::max(xFrom, 0);
    xTo = std::min(xTo, image.width - t.cols);
    for (int x = xFrom; x <= xTo; ++x) {
        long long sum = 0;
        for (int r = 0; r < t.rows && sum < bestSum; ++r) {
            const int* expected = &t.grey[static_cast<std::size_t>(r) * t.cols];
            for (int c = 0; c < t.cols; ++c) {
                sum += std::abs(grey(image.at(x + c, t.top + r)) - expected[c]);
            }
        }
        if (sum < bestSum) {
            bestSum = sum;
            best.x = x;
        }
    }
    if (best.x >= 0) {
        best.cost = static_cast<double>(bestSum) / (static_cast<double>(t.rows) * t.cols);
    }
    return best;
}

struct Layout
{
    int captionRow = kCaptionRow;
    int contentTop = 0;    // first client row
    int contentBottom = 0; // last frame row
    Template leftTemplate;  // first button of the top row
    Template rightTemplate; // last button of the top row
};

struct Sample
{
    double timeMs = 0;
    bool frameFound = false;
    int frameLeft = 0;
    int frameRight = 0;
    int leftGap = 0;   // first button vs left frame edge
    int rightGap = 0;  // right frame edge vs last button
    double leftCost = 1e9;
    double rightCost = 1e9;
    int seeThrough = 0; // widest run of backdrop pixels inside the frame
};

Sample analyze(const Image& image, const Layout& layout)
{
    Sample s;
    const int y = layout.captionRow;
    int left = 0;
    while (left < image.width && isBackdrop(image.at(left, y))) {
        ++left;
    }
    int right = image.width - 1;
    while (right >= 0 && isBackdrop(image.at(right, y))) {
        --right;
    }
    if (left >= right) {
        return s;
    }
    s.frameFound = true;
    s.frameLeft = left;
    s.frameRight = right;

    const Match l = findTemplate(image, layout.leftTemplate, left, right);
    const Match r = findTemplate(image, layout.rightTemplate, left, right);
    s.leftGap = l.x - left;
    s.rightGap = right - (r.x + layout.rightTemplate.cols - 1);
    s.leftCost = l.cost;
    s.rightCost = r.cost;

    for (int row = layout.contentTop; row < layout.contentBottom; row += 4) {
        int run = 0;
        for (int x = left + 1; x < right; ++x) {
            if (isBackdrop(image.at(x, row))) {
                s.seeThrough = std::max(s.seeThrough, ++run);
            } else {
                run = 0;
            }
        }
    }
    return s;
}

// Picks the top-row line with the most detail (button text) inside both template areas.
int pickBandCentre(const Image& image, int firstRow, int lastRow, int left, int right)
{
    int bestRow = firstRow;
    int bestScore = -1;
    for (int y = firstRow; y <= lastRow; ++y) {
        int score = 0;
        auto count = [&](int from, int to) {
            for (int x = from; x < to; ++x) {
                if (std::abs(grey(image.at(x + 1, y)) - grey(image.at(x, y))) > 40) {
                    ++score;
                }
            }
        };
        count(left + kTemplateInset, left + kTemplateInset + kTemplateWidth);
        count(right - kTemplateInset - kTemplateWidth, right - kTemplateInset);
        if (score > bestScore) {
            bestScore = score;
            bestRow = y;
        }
    }
    return bestRow;
}

// ---------------------------------------------------------------- windows and input

void pumpFor(int ms)
{
    const auto end = Clock::now() + std::chrono::milliseconds(ms);
    do {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(1);
    } while (Clock::now() < end);
}

void mouseButton(bool down)
{
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
    SendInput(1, &input, sizeof(INPUT));
}

RECT frameBounds(HWND hwnd)
{
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r)))) {
        GetWindowRect(hwnd, &r);
    }
    return r;
}

struct FindData
{
    DWORD pid;
    HWND found;
};

BOOL CALLBACK findWindowProc(HWND hwnd, LPARAM param)
{
    auto* data = reinterpret_cast<FindData*>(param);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == data->pid && IsWindowVisible(hwnd) && GetWindow(hwnd, GW_OWNER) == nullptr
        && GetWindowTextLengthW(hwnd) > 0) {
        data->found = hwnd;
        return FALSE;
    }
    return TRUE;
}

HWND waitForMainWindow(DWORD pid, int timeoutMs)
{
    const auto end = Clock::now() + std::chrono::milliseconds(timeoutMs);
    while (Clock::now() < end) {
        FindData data{pid, nullptr};
        EnumWindows(findWindowProc, reinterpret_cast<LPARAM>(&data));
        if (data.found) {
            return data.found;
        }
        pumpFor(50);
    }
    return nullptr;
}

HWND createBackdrop()
{
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hbrBackground = CreateSolidBrush(RGB(255, 0, 255));
    wc.lpszClassName = L"DuoResizeProbeBackdrop";
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"",
                                WS_POPUP | WS_VISIBLE, g_screen.left, g_screen.top, g_screen.right - g_screen.left,
                                g_screen.bottom - g_screen.top, nullptr, nullptr, wc.hInstance, nullptr);
    pumpFor(200);
    return hwnd;
}

// ---------------------------------------------------------------- one run

enum class Edge { Right, Left };

const char* edgeName(Edge edge) { return edge == Edge::Right ? "right" : "left"; }

struct RunResult
{
    Edge edge = Edge::Right;
    int step = 0;
    int run = 0;
    int captures = 0;
    int mismatched = 0;   // either gap off by more than the tolerance, or no usable match
    int worst = 0;        // largest main gap difference in px
    int otherWorst = 0;   // largest difference of the other edge's gap in px
    int seeThrough = 0;   // captures with a see-through strip inside the frame
    int widestStrip = 0;  // px
    int garbled = 0;      // captures where the top row could not be found (ghost, smear)
    int restGap = 0;
    int releaseGap = 0;
    double dragMs = 0;
    // Resize frames the app reported while the mouse button was down (DUO only, see
    // framesPath): count, frames over 16 ms, longest frame.
    int frames = 0;
    int framesOver16 = 0;
    double longestFrameMs = 0;
};

// DUO appends one line per resize frame to this file (DUO_RESIZE_PROBE, set for the app
// started by this tool): "frame <wall us> <width> <frame ms> <resize ms> <paint ms>".
fs::path framesPath(const fs::path& out) { return out / "frames.txt"; }

std::uintmax_t fileSizeOf(const fs::path& path)
{
    std::error_code error;
    const std::uintmax_t size = fs::file_size(path, error);
    return error ? 0 : size;
}

// Times of every frame read while the mouse button was down, over all runs of this session:
// "frame", "resize", "paint" and the parts DUO writes as name=ms (see src/app/resize_probe.h).
// Kept in the order DUO writes them.
std::vector<std::pair<std::string, std::vector<double>>> g_frameParts;

std::vector<double>& framePart(const std::string& name)
{
    for (auto& [partName, values] : g_frameParts) {
        if (partName == name) {
            return values;
        }
    }
    g_frameParts.emplace_back(name, std::vector<double>{});
    return g_frameParts.back().second;
}

double percentile(std::vector<double> values, double p)
{
    if (values.empty()) {
        return 0;
    }
    std::sort(values.begin(), values.end());
    const auto index = static_cast<std::size_t>(p * static_cast<double>(values.size() - 1) + 0.5);
    return values[std::min(index, values.size() - 1)];
}

// Prints mean, median, 90th percentile and longest of each frame part (DUO only).
void printFrameParts()
{
    if (g_frameParts.empty()) {
        return;
    }
    std::printf("frame parts while dragging, ms (%zu frames): mean / median / 90 %% / longest\n",
                g_frameParts.front().second.size());
    for (const auto& [name, values] : g_frameParts) {
        double sum = 0;
        for (const double v : values) {
            sum += v;
        }
        std::printf("  %-12s %6.2f / %6.2f / %6.2f / %6.2f\n", name.c_str(),
                    values.empty() ? 0.0 : sum / static_cast<double>(values.size()),
                    percentile(values, 0.5), percentile(values, 0.9), percentile(values, 1.0));
    }
}

// Reads the frame lines written between two file sizes.
void readFrames(const fs::path& path, std::uintmax_t begin, std::uintmax_t end, RunResult& result)
{
    std::ifstream file(path, std::ios::binary);
    if (!file || end <= begin) {
        return;
    }
    file.seekg(static_cast<std::streamoff>(begin));
    std::string line;
    while (static_cast<std::uintmax_t>(file.tellg()) < end && std::getline(file, line)) {
        std::istringstream fields(line);
        std::string word;
        long long wall = 0;
        int width = 0;
        double frameMs = 0;
        double resizeMs = 0;
        double paintMs = 0;
        if (fields >> word >> wall >> width >> frameMs >> resizeMs >> paintMs && word == "frame") {
            ++result.frames;
            result.framesOver16 += frameMs > 16.0 ? 1 : 0;
            result.longestFrameMs = std::max(result.longestFrameMs, frameMs);
            framePart("frame").push_back(frameMs);
            framePart("resize").push_back(resizeMs);
            framePart("paint").push_back(paintMs);
            std::string part;
            while (fields >> part) {
                const auto equals = part.find('=');
                if (equals != std::string::npos) {
                    framePart(part.substr(0, equals)).push_back(std::stod(part.substr(equals + 1)));
                }
            }
        }
    }
}

struct CaptureShared
{
    std::atomic<bool> running{true};
    std::atomic<bool> turned{false};
    std::vector<Sample> samples;
    Image worst;
    int worstDiff = -1;
    Image middle;
};

RunResult runCase(HWND hwnd, RECT restWindow, Edge edge, int step, int run, const Options& options)
{
    RunResult result;
    result.edge = edge;
    result.step = step;
    result.run = run;

    SetWindowPos(hwnd, HWND_TOPMOST, restWindow.left, restWindow.top,
                 restWindow.right - restWindow.left, restWindow.bottom - restWindow.top,
                 SWP_SHOWWINDOW | SWP_NOACTIVATE);
    pumpFor(700);

    const RECT frame = frameBounds(hwnd);
    RECT area{std::max(g_screen.left, frame.left - options.distance - 60L), frame.top,
              std::min(g_screen.right, frame.right + options.distance + 60L), frame.bottom};

    POINT clientOrigin{0, 0};
    ClientToScreen(hwnd, &clientOrigin);

    ScreenGrabber restGrabber(area);
    const Image rest = restGrabber.grab();

    Layout layout;
    int restLeft = 0;
    while (restLeft < rest.width && isBackdrop(rest.at(restLeft, layout.captionRow))) {
        ++restLeft;
    }
    int restRight = rest.width - 1;
    while (restRight > 0 && isBackdrop(rest.at(restRight, layout.captionRow))) {
        --restRight;
    }
    const int clientTop = clientOrigin.y - area.top;
    layout.contentTop = clientTop;
    layout.contentBottom = rest.height - 2;
    const int centre = pickBandCentre(rest, clientTop + 4, clientTop + 50, restLeft, restRight);
    const int bandTop = centre - kBandRows / 2;
    layout.leftTemplate = cutTemplate(rest, restLeft + kTemplateInset, bandTop, kTemplateWidth, kBandRows);
    layout.rightTemplate = cutTemplate(rest, restRight - kTemplateInset - kTemplateWidth + 1, bandTop,
                                       kTemplateWidth, kBandRows);

    const Sample restSample = analyze(rest, layout);
    auto mainGap = [edge](const Sample& s) { return edge == Edge::Right ? s.rightGap : s.leftGap; };
    auto otherGap = [edge](const Sample& s) { return edge == Edge::Right ? s.leftGap : s.rightGap; };
    result.restGap = mainGap(restSample);
    const int restOther = otherGap(restSample);

    // Capture thread: grabs and analyses the screen every captureMs while the edge moves.
    CaptureShared shared;
    const auto start = Clock::now();
    std::thread capturer([&] {
        ScreenGrabber grabber(area);
        while (shared.running.load()) {
            const auto t = Clock::now();
            Image image = grabber.grab();
            Sample s = analyze(image, layout);
            s.timeMs = std::chrono::duration<double, std::milli>(t - start).count();
            const int diff = s.frameFound ? std::max(std::abs(mainGap(s) - result.restGap),
                                                     std::abs(otherGap(s) - restOther))
                                          : 9999;
            if (diff > shared.worstDiff) {
                shared.worstDiff = diff;
                shared.worst = image;
            }
            if (shared.turned.load() && shared.middle.pixels.empty()) {
                shared.middle = std::move(image);
            }
            shared.samples.push_back(s);
            std::this_thread::sleep_until(t + std::chrono::milliseconds(options.captureMs));
        }
    });

    const int midY = (frame.top + frame.bottom) / 2;
    int x = edge == Edge::Right ? frame.right + 2 : frame.left - 3;
    const int direction = edge == Edge::Right ? 1 : -1;
    SetCursorPos(x, midY);
    pumpFor(60);
    const std::uintmax_t framesBegin = fileSizeOf(framesPath(options.out));
    mouseButton(true);
    pumpFor(120);
    const int moves = options.distance / step;
    const auto dragStart = Clock::now();
    for (int i = 0; i < moves; ++i) {
        x += direction * step;
        SetCursorPos(x, midY);
        pumpFor(options.intervalMs);
    }
    shared.turned = true;
    for (int i = 0; i < moves; ++i) {
        x -= direction * step;
        SetCursorPos(x, midY);
        pumpFor(options.intervalMs);
    }
    result.dragMs = std::chrono::duration<double, std::milli>(Clock::now() - dragStart).count();
    mouseButton(false);
    pumpFor(60);
    readFrames(framesPath(options.out), framesBegin, fileSizeOf(framesPath(options.out)), result);
    shared.running = false;
    capturer.join();
    pumpFor(400);

    const Sample released = analyze(restGrabber.grab(), layout);
    result.releaseGap = mainGap(released);
    const int releaseOther = otherGap(released);

    for (const Sample& s : shared.samples) {
        ++result.captures;
        // Both sides count: on a left-edge drag a late frame shows on the right side.
        const bool garbled =
            !s.frameFound || s.leftCost > kGarbledCost || s.rightCost > kGarbledCost;
        const int diff = std::abs(mainGap(s) - result.releaseGap);
        const int otherDiff = std::abs(otherGap(s) - releaseOther);
        if (garbled) {
            ++result.garbled;
        }
        if (garbled || diff > options.tolerance || otherDiff > options.tolerance) {
            ++result.mismatched;
        }
        if (!garbled) {
            result.worst = std::max(result.worst, diff);
            result.otherWorst = std::max(result.otherWorst, otherDiff);
        }
        if (s.seeThrough >= 2) {
            ++result.seeThrough;
            result.widestStrip = std::max(result.widestStrip, s.seeThrough);
        }
    }

    char name[64];
    std::snprintf(name, sizeof(name), "%s-%02dpx-run%d", edgeName(edge), step, run);
    if (!shared.middle.pixels.empty()) {
        saveBmp(shared.middle, options.out / (std::string(name) + "-middle.bmp"));
    }
    if (!shared.worst.pixels.empty()) {
        saveBmp(shared.worst, options.out / (std::string(name) + "-worst.bmp"));
    }
    return result;
}

// ---------------------------------------------------------------- maximize mode

// Captures are kept at 1/kShrink of the screen size in both directions (memory, speed).
constexpr int kShrink = 4;
constexpr int kMaximizeCaptureMs = 16;
constexpr double kBadPct = 10.0; // % of the new area; a capture above this is "bad"

Image shrink(const Image& image)
{
    Image reduced;
    reduced.width = image.width / kShrink;
    reduced.height = image.height / kShrink;
    reduced.pixels.resize(static_cast<std::size_t>(reduced.width) * reduced.height);
    for (int y = 0; y < reduced.height; ++y) {
        for (int x = 0; x < reduced.width; ++x) {
            reduced.pixels[static_cast<std::size_t>(y) * reduced.width + x] = image.at(x * kShrink, y * kShrink);
        }
    }
    return reduced;
}

int quantize(std::uint32_t p) { return (red(p) >> 3) << 10 | (green(p) >> 3) << 5 | (blue(p) >> 3); }

enum class Method { Api, DoubleClick };

const char* methodName(Method m) { return m == Method::Api ? "api" : "dblclick"; }

struct MaximizeResult
{
    int captures = 0;
    int bad = 0;            // captures with > kBadPct dark or foreign pixels in the new area
    double darkPct = 0;     // worst capture
    double foreignPct = 0;  // worst capture
    double firstBadMs = -1;
    double lastBadMs = -1;
    double settledDarkPct = 0;
    double settleMs = -1; // first capture from which the new area stays like the settled window
    Image worstImage;
    struct Point
    {
        double ms;
        double darkPct;
        double foreignPct;
    };
    std::vector<Point> series; // one point per capture
};

void doubleClick(int x, int y)
{
    SetCursorPos(x, y);
    pumpFor(40);
    for (int i = 0; i < 2; ++i) {
        mouseButton(true);
        mouseButton(false);
        pumpFor(30);
    }
}

// Maximizes the window and captures the screen every ~16 ms for options.watchMs.
// Counts captures where the area the window grows into (maximized client area minus the
// old frame) is dark (grey < 48) or has colours that the settled window does not have.
MaximizeResult measureMaximize(HWND hwnd, Method method, const Options& options)
{
    MaximizeResult result;
    const RECT oldFrame = frameBounds(hwnd);
    const RECT screen = g_screen;

    std::vector<std::pair<double, Image>> captures;
    std::atomic<bool> running{true};
    const auto start = Clock::now();
    std::thread capturer([&] {
        ScreenGrabber grabber(screen);
        while (running.load()) {
            const auto t = Clock::now();
            Image reduced = shrink(grabber.grab());
            captures.emplace_back(std::chrono::duration<double, std::milli>(t - start).count(),
                                  std::move(reduced));
            std::this_thread::sleep_until(t + std::chrono::milliseconds(kMaximizeCaptureMs));
        }
    });

    pumpFor(30);
    if (method == Method::Api) {
        ShowWindowAsync(hwnd, SW_MAXIMIZE);
    } else {
        doubleClick((oldFrame.left + oldFrame.right) / 2, oldFrame.top + 14);
    }
    pumpFor(options.watchMs);
    running = false;
    capturer.join();
    pumpFor(300);

    ScreenGrabber grabber(screen);
    const Image settled = shrink(grabber.grab());
    RECT client{};
    GetClientRect(hwnd, &client);
    POINT origin{0, 0};
    ClientToScreen(hwnd, &origin);
    OffsetRect(&client, origin.x, origin.y);

    // Pixels of the new area, in shrunken coordinates.
    std::vector<std::size_t> area;
    for (int y = client.top / kShrink; y < client.bottom / kShrink && y < settled.height; ++y) {
        for (int x = client.left / kShrink; x < client.right / kShrink && x < settled.width; ++x) {
            const int sx = x * kShrink;
            const int sy = y * kShrink;
            const bool inOld = sx >= oldFrame.left && sx < oldFrame.right && sy >= oldFrame.top
                               && sy < oldFrame.bottom;
            if (!inOld) {
                area.push_back(static_cast<std::size_t>(y) * settled.width + x);
            }
        }
    }
    if (area.empty()) {
        return result;
    }
    std::vector<bool> known(1 << 15, false);
    int settledDark = 0;
    for (const std::size_t i : area) {
        known[static_cast<std::size_t>(quantize(settled.pixels[i]))] = true;
        settledDark += grey(settled.pixels[i]) < 48 ? 1 : 0;
    }
    result.settledDarkPct = 100.0 * settledDark / static_cast<double>(area.size());

    double worstScore = -1;
    bool settledSoFar = false;
    for (auto it = captures.rbegin(); it != captures.rend(); ++it) {
        int changed = 0;
        for (const std::size_t i : area) {
            const std::uint32_t a = it->second.pixels[i];
            const std::uint32_t b = settled.pixels[i];
            changed += std::abs(grey(a) - grey(b)) > 8 ? 1 : 0;
        }
        if (100.0 * changed / static_cast<double>(area.size()) > 1.0) {
            break;
        }
        settledSoFar = true;
        result.settleMs = it->first;
    }
    if (!settledSoFar) {
        result.settleMs = -1;
    }
    for (const auto& [ms, image] : captures) {
        int dark = 0;
        int foreign = 0;
        for (const std::size_t i : area) {
            const std::uint32_t p = image.pixels[i];
            // The magenta backdrop is what was there before the window grew: not counted.
            dark += grey(p) < 48 ? 1 : 0;
            foreign += known[static_cast<std::size_t>(quantize(p))] || isBackdrop(p) ? 0 : 1;
        }
        const double darkPct = 100.0 * dark / static_cast<double>(area.size());
        const double foreignPct = 100.0 * foreign / static_cast<double>(area.size());
        ++result.captures;
        result.series.push_back({ms, darkPct, foreignPct});
        result.darkPct = std::max(result.darkPct, darkPct);
        result.foreignPct = std::max(result.foreignPct, foreignPct);
        if (darkPct > kBadPct || foreignPct > kBadPct) {
            ++result.bad;
            if (result.firstBadMs < 0) {
                result.firstBadMs = ms;
            }
            result.lastBadMs = ms;
        }
        if (darkPct + foreignPct > worstScore) {
            worstScore = darkPct + foreignPct;
            result.worstImage = image;
        }
    }
    return result;
}

int runMaximizeMode(const Options& options)
{
    const HWND backdrop = createBackdrop();
    std::ofstream csv(options.out / "maximize-results.csv");
    std::ofstream seriesCsv(options.out / "maximize-captures.csv");
    seriesCsv << "method,start,maximize,ms,dark_pct,foreign_pct\n";
    csv << "method,start,maximize,captures,bad,worst_dark_pct,worst_foreign_pct,first_bad_ms,"
           "last_bad_ms,settled_dark_pct,final_look_ms\n";
    int exitCode = 0;
    for (const Method method : {Method::Api, Method::DoubleClick}) {
        for (int run = 1; run <= options.starts; ++run) {
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            std::wstring commandLine = L"\"" + options.exe + L"\" " + options.appArgs;
            const std::wstring workDir = fs::path(options.exe).parent_path().wstring();
            if (!CreateProcessW(options.exe.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0,
                                nullptr, workDir.empty() ? nullptr : workDir.c_str(), &si, &pi)) {
                std::fprintf(stderr, "cannot start the app (error %lu)\n", GetLastError());
                exitCode = 1;
                break;
            }
            const HWND window = waitForMainWindow(pi.dwProcessId, 15000);
            if (window) {
                placeWindow(window, options.distance);
                pumpFor(options.delayMs);
                for (int pass = 1; pass <= 2; ++pass) {
                    const MaximizeResult r = measureMaximize(window, method, options);
                    std::printf("%-8s start %d maximize %d: %3d captures, %2d bad, worst dark %5.1f %%, "
                                "worst foreign %5.1f %%, bad from %.0f to %.0f ms, final look from %.0f ms\n",
                                methodName(method), run, pass, r.captures, r.bad, r.darkPct, r.foreignPct,
                                r.firstBadMs, r.lastBadMs, r.settleMs);
                    std::fflush(stdout);
                    csv << methodName(method) << ',' << run << ',' << pass << ',' << r.captures << ','
                        << r.bad << ',' << r.darkPct << ',' << r.foreignPct << ',' << r.firstBadMs << ','
                        << r.lastBadMs << ',' << r.settledDarkPct << ',' << r.settleMs << '\n';
                    for (const auto& point : r.series) {
                        seriesCsv << methodName(method) << ',' << run << ',' << pass << ',' << point.ms << ','
                                  << point.darkPct << ',' << point.foreignPct << '\n';
                    }
                    char name[64];
                    std::snprintf(name, sizeof(name), "max-%s-start%d-pass%d-worst.bmp", methodName(method),
                                  run, pass);
                    if (!r.worstImage.pixels.empty()) {
                        saveBmp(r.worstImage, options.out / name);
                    }
                    ShowWindowAsync(window, SW_RESTORE);
                    pumpFor(1000);
                }
                PostMessageW(window, WM_CLOSE, 0, 0);
            } else {
                std::fprintf(stderr, "the app window did not appear\n");
                exitCode = 1;
            }
            if (WaitForSingleObject(pi.hProcess, 5000) != WAIT_OBJECT_0) {
                TerminateProcess(pi.hProcess, 0);
            }
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            pumpFor(300);
        }
    }
    DestroyWindow(backdrop);
    return exitCode;
}

// ---------------------------------------------------------------- start mode (task 017)

// Starts the app `options.starts` times (with --app-args, for example a saved state with a
// maximized window) and captures the screen every ~16 ms from just before the start until
// options.watchMs after the window appeared. A capture is "bad" when more than kBadPct of the
// window's settled client area is dark (grey < 48) where neither the screen before the start
// nor the settled window is dark: a black first frame.
int runStartMode(const Options& options)
{
    const RECT screen = g_screen;
    std::ofstream csv(options.out / "start-results.csv");
    csv << "start,captures,captures_with_window,bad,worst_dark_pct,first_bad_ms,maximized,foreground\n";
    int exitCode = 0;
    int totalBad = 0;
    int startsWithBad = 0;
    for (int run = 1; run <= options.starts; ++run) {
        Image before;
        {
            ScreenGrabber grabber(screen);
            before = shrink(grabber.grab());
        }
        std::vector<std::pair<double, Image>> captures;
        std::atomic<bool> running{true};
        const auto start = Clock::now();
        std::thread capturer([&] {
            ScreenGrabber grabber(screen);
            while (running.load()) {
                const auto t = Clock::now();
                Image reduced = shrink(grabber.grab());
                captures.emplace_back(std::chrono::duration<double, std::milli>(t - start).count(),
                                      std::move(reduced));
                std::this_thread::sleep_until(t + std::chrono::milliseconds(kMaximizeCaptureMs));
            }
        });

        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        std::wstring commandLine = L"\"" + options.exe + L"\" " + options.appArgs;
        const std::wstring workDir = fs::path(options.exe).parent_path().wstring();
        if (!CreateProcessW(options.exe.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0,
                            nullptr, workDir.empty() ? nullptr : workDir.c_str(), &si, &pi)) {
            running = false;
            capturer.join();
            std::fprintf(stderr, "cannot start the app (error %lu)\n", GetLastError());
            return 1;
        }
        const HWND window = waitForMainWindow(pi.dwProcessId, 15000);
        const double appearedMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        pumpFor(options.watchMs);
        running = false;
        capturer.join();

        if (!window) {
            std::fprintf(stderr, "the app window did not appear\n");
            exitCode = 1;
        } else {
            ScreenGrabber grabber(screen);
            const Image settled = shrink(grabber.grab());
            RECT client{};
            GetClientRect(window, &client);
            POINT origin{0, 0};
            ClientToScreen(window, &origin);
            OffsetRect(&client, origin.x, origin.y);
            const bool maximized = IsZoomed(window) != FALSE;
            const bool foreground = GetForegroundWindow() == window;

            std::vector<std::size_t> area;
            for (int y = std::max(0L, client.top) / kShrink; y < client.bottom / kShrink && y < settled.height; ++y) {
                for (int x = std::max(0L, client.left) / kShrink; x < client.right / kShrink && x < settled.width; ++x) {
                    const std::size_t i = static_cast<std::size_t>(y) * settled.width + x;
                    if (grey(settled.pixels[i]) >= 48 && grey(before.pixels[i]) >= 48) {
                        area.push_back(i);
                    }
                }
            }
            int bad = 0;
            int withWindow = 0;
            double worst = 0;
            double firstBad = -1;
            Image worstImage;
            for (const auto& [ms, image] : captures) {
                // Before the window appears its area shows the screen as it was: not dark.
                withWindow += ms + kMaximizeCaptureMs >= appearedMs - 100 ? 1 : 0;
                int dark = 0;
                for (const std::size_t i : area) {
                    dark += grey(image.pixels[i]) < 48 ? 1 : 0;
                }
                const double pct = area.empty() ? 0.0 : 100.0 * dark / static_cast<double>(area.size());
                if (pct > worst) {
                    worst = pct;
                    worstImage = image;
                }
                if (pct > kBadPct) {
                    ++bad;
                    if (firstBad < 0) {
                        firstBad = ms;
                    }
                }
            }
            totalBad += bad;
            startsWithBad += bad > 0 ? 1 : 0;
            std::printf("start %2d: %3zu captures, window after %.0f ms, %2d bad, worst dark %5.1f %%, "
                        "maximized %d, foreground %d\n",
                        run, captures.size(), appearedMs, bad, worst, maximized ? 1 : 0, foreground ? 1 : 0);
            std::fflush(stdout);
            csv << run << ',' << captures.size() << ',' << withWindow << ',' << bad << ',' << worst << ','
                << firstBad << ',' << (maximized ? 1 : 0) << ',' << (foreground ? 1 : 0) << '\n';
            if (bad > 0 && !worstImage.pixels.empty()) {
                char name[64];
                std::snprintf(name, sizeof(name), "start%02d-worst.bmp", run);
                saveBmp(worstImage, options.out / name);
            }
            PostMessageW(window, WM_CLOSE, 0, 0);
        }
        if (WaitForSingleObject(pi.hProcess, 5000) != WAIT_OBJECT_0) {
            TerminateProcess(pi.hProcess, 0);
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        pumpFor(500);
    }
    std::printf("%d starts: %d bad captures in total, %d starts with a bad capture\n", options.starts, totalBad,
                startsWithBad);
    return exitCode;
}

// ---------------------------------------------------------------- the screen (task 033)

struct Monitor
{
    RECT rect{};
    std::wstring device; // "\\.\DISPLAY1"
    bool primary = false;
    bool builtIn = false;
};

// The GDI device names of the screens built into the computer (a laptop's own panel).
std::vector<std::wstring> builtInDevices()
{
    std::vector<std::wstring> devices;
    UINT32 pathCount = 0;
    UINT32 modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
        return devices;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr)
        != ERROR_SUCCESS)
        return devices;
    for (UINT32 i = 0; i < pathCount; ++i) {
        const DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY technology = paths[i].targetInfo.outputTechnology;
        if (technology != DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL
            && technology != DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED
            && technology != DISPLAYCONFIG_OUTPUT_TECHNOLOGY_UDI_EMBEDDED)
            continue;
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof(source);
        source.header.adapterId = paths[i].sourceInfo.adapterId;
        source.header.id = paths[i].sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source.header) == ERROR_SUCCESS)
            devices.emplace_back(source.viewGdiDeviceName);
    }
    return devices;
}

std::vector<Monitor> monitors()
{
    std::vector<Monitor> list;
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR monitor, HDC, LPRECT, LPARAM data) -> BOOL {
            MONITORINFOEXW info{};
            info.cbSize = sizeof(info);
            if (GetMonitorInfoW(monitor, &info)) {
                Monitor entry;
                entry.rect = info.rcMonitor;
                entry.device = info.szDevice;
                entry.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
                reinterpret_cast<std::vector<Monitor>*>(data)->push_back(entry);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&list));
    const std::vector<std::wstring> builtIn = builtInDevices();
    for (Monitor& monitor : list)
        monitor.builtIn = std::find(builtIn.begin(), builtIn.end(), monitor.device) != builtIn.end();
    return list;
}

// Picks the screen of --screen: "builtin" (the built-in one, else the primary one), "primary",
// or its number in the list the probe prints. False when there is no such screen.
bool chooseScreen(const std::wstring& wanted)
{
    const std::vector<Monitor> list = monitors();
    int chosen = -1;
    for (int i = 0; i < static_cast<int>(list.size()); ++i) {
        if ((wanted == L"builtin" && list[i].builtIn) || (wanted == L"primary" && list[i].primary))
            chosen = chosen < 0 ? i : chosen;
    }
    if (chosen < 0 && wanted == L"builtin") {
        for (int i = 0; i < static_cast<int>(list.size()); ++i)
            chosen = list[i].primary ? i : chosen;
    }
    if (chosen < 0 && !wanted.empty() && std::iswdigit(wanted.front())) {
        const int number = std::stoi(wanted);
        if (number >= 1 && number <= static_cast<int>(list.size()))
            chosen = number - 1;
    }
    for (int i = 0; i < static_cast<int>(list.size()); ++i) {
        const RECT& r = list[i].rect;
        std::printf("screen %d: %ls %ldx%ld at %ld,%ld%s%s%s\n", i + 1, list[i].device.c_str(), r.right - r.left,
                    r.bottom - r.top, r.left, r.top, list[i].primary ? ", primary" : "",
                    list[i].builtIn ? ", built-in" : "", i == chosen ? "  <- used" : "");
    }
    if (chosen < 0)
        return false;
    g_screen = list[static_cast<std::size_t>(chosen)].rect;
    return true;
}

// ---------------------------------------------------------------- main

bool parseArgs(int argc, wchar_t** argv, Options& options)
{
    for (int i = 1; i < argc; ++i) {
        const std::wstring arg = argv[i];
        auto next = [&]() -> std::wstring { return i + 1 < argc ? argv[++i] : L""; };
        if (arg == L"--out") {
            options.out = next();
        } else if (arg == L"--runs") {
            options.runs = std::stoi(next());
        } else if (arg == L"--distance") {
            options.distance = std::stoi(next());
        } else if (arg == L"--interval") {
            options.intervalMs = std::stoi(next());
        } else if (arg == L"--maximize") {
            options.maximize = true;
        } else if (arg == L"--start") {
            options.start = true;
        } else if (arg == L"--starts") {
            options.starts = std::stoi(next());
        } else if (arg == L"--delay") {
            options.delayMs = std::stoi(next());
        } else if (arg == L"--watch") {
            options.watchMs = std::stoi(next());
        } else if (arg == L"--app-args") {
            options.appArgs = next();
        } else if (arg == L"--screen") {
            options.screen = next();
        } else if (arg == L"--steps") {
            options.steps.clear();
            std::wstring list = next();
            std::size_t pos = 0;
            while (pos < list.size()) {
                const std::size_t comma = list.find(L',', pos);
                options.steps.push_back(std::stoi(list.substr(pos, comma - pos)));
                pos = comma == std::wstring::npos ? list.size() : comma + 1;
            }
        } else if (options.exe.empty()) {
            options.exe = arg;
        } else {
            return false;
        }
    }
    return !options.exe.empty();
}

} // namespace

int wmain(int argc, wchar_t** argv)
{
    Options options;
    if (!parseArgs(argc, argv, options)) {
        std::fprintf(stderr,
                     "usage: resize-probe <path to duo.exe> [--screen builtin|primary|N] [--out DIR] [--runs N] [--distance PX]\n"
                     "                    [--interval MS] [--steps 2,10,25] [--app-args \"ARGS\"]\n"
                     "       resize-probe <path to duo.exe> --maximize [--out DIR] [--starts N] [--watch MS]\n"
                     "                    [--delay MS] [--app-args \"ARGS\"]\n"
                     "       resize-probe <path to duo.exe> --start [--out DIR] [--starts N] [--watch MS]\n"
                     "                    [--app-args \"ARGS\"]\n");
        return 2;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!chooseScreen(options.screen)) {
        std::fprintf(stderr, "no screen \"%ls\"\n", options.screen.c_str());
        return 2;
    }
    timeBeginPeriod(1);
    fs::create_directories(options.out);
    if (options.start) {
        const int code = runStartMode(options);
        timeEndPeriod(1);
        return code;
    }
    if (options.maximize) {
        const int code = runMaximizeMode(options);
        timeEndPeriod(1);
        return code;
    }

    // The app inherits this variable: DUO then reports its resize frame times (other
    // programs ignore it).
    fs::remove(framesPath(options.out));
    SetEnvironmentVariableW(L"DUO_RESIZE_PROBE", fs::absolute(framesPath(options.out)).c_str());

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring commandLine = L"\"" + options.exe + L"\" " + options.appArgs;
    const std::wstring workDir = fs::path(options.exe).parent_path().wstring();
    if (!CreateProcessW(options.exe.c_str(), commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        workDir.empty() ? nullptr : workDir.c_str(), &si, &pi)) {
        std::fprintf(stderr, "cannot start the app (error %lu)\n", GetLastError());
        return 1;
    }
    const HWND window = waitForMainWindow(pi.dwProcessId, 15000);
    if (!window) {
        std::fprintf(stderr, "the app window did not appear\n");
        TerminateProcess(pi.hProcess, 1);
        return 1;
    }
    const HWND backdrop = createBackdrop();
    placeWindow(window, options.distance);
    pumpFor(500);
    RECT restWindow{};
    GetWindowRect(window, &restWindow);
    const RECT frame = frameBounds(window);
    std::printf("window frame %ldx%ld at %ld,%ld; dpi %u; distance %d px; move every %d ms; "
                "capture every %d ms; tolerance %d px\n",
                frame.right - frame.left, frame.bottom - frame.top, frame.left, frame.top,
                GetDpiForWindow(window), options.distance, options.intervalMs, options.captureMs,
                options.tolerance);
    const LONG room = std::min(frame.left - g_screen.left, g_screen.right - frame.right);
    if (room < options.distance)
        std::printf("warning: the screen has room for only %ld px beside the window, not %d (--distance)\n", room,
                    options.distance);

    std::ofstream csv(options.out / "results.csv");
    csv << "edge,step_px,run,captures,mismatched,mismatched_pct,worst_px,other_edge_worst_px,"
           "see_through_captures,widest_strip_px,garbled,rest_gap,release_gap,drag_ms,speed_px_s,"
           "frames,frames_over_16ms,longest_frame_ms\n";
    std::vector<RunResult> results;
    for (const Edge edge : {Edge::Right, Edge::Left}) {
        for (const int step : options.steps) {
            for (int run = 1; run <= options.runs; ++run) {
                const RunResult r = runCase(window, restWindow, edge, step, run, options);
                const double pct = r.captures ? 100.0 * r.mismatched / r.captures : 0.0;
                const double speed = r.dragMs > 0 ? 2.0 * options.distance / (r.dragMs / 1000.0) : 0.0;
                std::printf("%-5s %2d px run %d: %3d captures, %3d mismatched (%5.1f %%), worst %3d px, "
                            "other edge worst %3d px, see-through %d (widest %d px), garbled %d, "
                            "gap rest/release %d/%d, %.0f px/s; frames %d, over 16 ms %d, "
                            "longest %.1f ms\n",
                            edgeName(r.edge), r.step, r.run, r.captures, r.mismatched, pct, r.worst,
                            r.otherWorst, r.seeThrough, r.widestStrip, r.garbled, r.restGap, r.releaseGap,
                            speed, r.frames, r.framesOver16, r.longestFrameMs);
                std::fflush(stdout);
                csv << edgeName(r.edge) << ',' << r.step << ',' << r.run << ',' << r.captures << ','
                    << r.mismatched << ',' << pct << ',' << r.worst << ',' << r.otherWorst << ','
                    << r.seeThrough << ',' << r.widestStrip << ',' << r.garbled << ',' << r.restGap << ','
                    << r.releaseGap << ',' << r.dragMs << ',' << speed << ',' << r.frames << ','
                    << r.framesOver16 << ',' << r.longestFrameMs << '\n';
                results.push_back(r);
            }
        }
    }

    printFrameParts();

    DestroyWindow(backdrop);
    PostMessageW(window, WM_CLOSE, 0, 0);
    if (WaitForSingleObject(pi.hProcess, 5000) != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 0);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    timeEndPeriod(1);
    return 0;
}
