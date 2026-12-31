// "Install or Update.exe": installs the game from the player's own disc image and brings it to the
// newest release, in a window in the style of the game's menus.
//
// The work is the scripts' (tools/install/install.ps1, update.ps1 and the ones for other discs),
// which run hidden with their output read here: this window asks before, shows how far they are
// (setup_logic.h) and says what went wrong. It is a program apart from the game and from
// Dorgenark.exe, and comes built in the release's zip (tools/release/source_zip.py --setup), as
// nothing is there to build it with yet. It looks like the in-game launcher (look.h).
//
//   "Install or Update.exe"           install, or play and the rest once it is
//   "Install or Update.exe" --update  updates at once (the game's own notice starts it so); while
//                                     the game runs it waits for the player to close it
//
// For tests: RG_SETUP_ROOT, another folder than this program's; RG_SETUP_RELEASES, a file in
// place of GitHub's answer; RG_SETUP_ZIP, a zip in place of the download; RG_SETUP_PLAIN=1,
// never the disc's pictures; RG_SETUP_SHOT=FILE.png
// with RG_SETUP_PAGE and RG_SETUP_STATE, a picture of a page, no window; RG_SETUP_ROW, its row;
// RG_SETUP_AWAY=1, a window off the screen that never takes the keyboard.

#include "look.h"

#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <winhttp.h>
#include <xinput.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "setup_logic.h"

namespace
{

using namespace Gdiplus;
using namespace rg::setup;

constexpr wchar_t kTitle[] = L"Dorgenark Setup";
constexpr wchar_t kClass[] = L"DorgenarkSetup";
constexpr UINT kOutput = WM_APP + 1, kEnded = WM_APP + 2, kReleases = WM_APP + 3, kLook = WM_APP + 4;

std::wstring wide(const std::string &text)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n);
    return out;
}

std::wstring variable(const wchar_t *name)
{
    wchar_t value[2048];
    const DWORD n = GetEnvironmentVariableW(name, value, 2048);
    return n > 0 && n < 2048 ? std::wstring(value, n) : std::wstring();
}

bool exists(const std::wstring &path)
{
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::string readFile(const std::wstring &path, size_t most = 4u << 20)
{
    std::string out;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return out;
    char block[8192];
    DWORD got = 0;
    while (out.size() < most && ReadFile(file, block, sizeof block, &got, nullptr) && got > 0)
        out.append(block, got);
    CloseHandle(file);
    return out;
}

uint64_t fileSize(const std::wstring &path)
{
    WIN32_FILE_ATTRIBUTE_DATA data{};
    return GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)
               ? static_cast<uint64_t>(data.nFileSizeHigh) << 32 | data.nFileSizeLow
               : 0u;
}

// ---- What is there -----------------------------------------------------------------------------

struct Folder
{
    std::wstring root;
    bool whole = false, installed = false, disc = false, european = false, undub = false, git = false, launcher = false;
    bool unfinished = false; // an update stopped between its files and its build (update.ps1)
    std::string version;
    uint64_t isoSize = 0u, free = 0u;
    std::wstring problem;

    void look()
    {
        whole = exists(root + L"\\setup.py") && exists(root + L"\\tools\\install\\install.ps1");
        disc = exists(root + L"\\disc\\manifest.json") && exists(root + L"\\disc\\SCUS_974.90");
        installed = disc && exists(root + L"\\build\\game\\src\\roguegalaxy.exe") && exists(root + L"\\Dorgenark.exe");
        european = exists(root + L"\\disc\\EU");
        undub = exists(root + L"\\disc\\JA");
        git = exists(root + L"\\.git");
        unfinished = exists(root + L"\\build\\update\\unfinished");
        launcher = exists(root + L"\\recompdata") || variable(L"RECOMPLAUNCHER") == L"1";
        version = rg::setup::versionName(readFile(root + L"\\REVISION", 200));
        if (version.empty())
        {
            const std::string project = readFile(root + L"\\CMakeLists.txt", 8192);
            const size_t at = project.find("project(Dorgenark");
            const size_t number = at == std::string::npos ? at : project.find("VERSION ", at);
            if (number != std::string::npos)
                version = rg::setup::versionName(project.substr(number + 8, 20));
        }
        const std::string hashes = readFile(root + L"\\config\\SCUS_974.90\\hashes.json");
        const size_t iso = hashes.find("\"iso\""), size = iso == std::string::npos ? iso : hashes.find("\"size\"", iso);
        isoSize = size == std::string::npos ? 0u : std::strtoull(hashes.c_str() + hashes.find(':', size) + 1, nullptr, 10);
        ULARGE_INTEGER bytes{};
        free = GetDiskFreeSpaceExW(root.c_str(), &bytes, nullptr, nullptr) ? bytes.QuadPart : 0u;

        problem.clear();
        if (!whole)
            problem = L"The game's files are not beside this program. Extract the whole zip first, then start Install or Update from the "
                      L"extracted folder.";
        else if (root.rfind(L"\\\\", 0) == 0)
            problem = L"This folder is on the network. Move it to a drive of this PC and start Install or Update there.";
        else
            for (const wchar_t *name : {L"OneDrive", L"OneDriveConsumer", L"OneDriveCommercial"})
            {
                const std::wstring cloud = variable(name);
                if (!cloud.empty() && _wcsnicmp((root + L"\\").c_str(), (cloud + L"\\").c_str(), cloud.size() + 1) == 0)
                    problem = L"This folder is inside OneDrive, which would upload everything the install writes. Move it out, to C:\\Games "
                              L"for example, and start Install or Update there.";
            }
        if (problem.empty() && !installed)
        {
            const uint64_t need = (disc ? 9ull : 16ull) << 30;
            if (free != 0u && free < need)
                problem = L"This drive has " + std::to_wstring(free >> 30) + L" GB free, and the install needs about " +
                          std::to_wstring(need >> 30) + L" GB.";
        }
    }
};

// The game or its launcher running from this folder.
bool gameRuns(const std::wstring &root)
{
    HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (all == INVALID_HANDLE_VALUE)
        return false;
    bool runs = false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof entry;
    for (BOOL more = Process32FirstW(all, &entry); more && !runs; more = Process32NextW(all, &entry))
    {
        if (_wcsicmp(entry.szExeFile, L"roguegalaxy.exe") != 0 && _wcsicmp(entry.szExeFile, L"Dorgenark.exe") != 0)
            continue;
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        wchar_t path[1024];
        DWORD n = 1024;
        runs = !process || !QueryFullProcessImageNameW(process, 0, path, &n) || _wcsnicmp(path, (root + L"\\").c_str(), root.size() + 1) == 0;
        if (process)
            CloseHandle(process);
    }
    CloseHandle(all);
    return runs;
}

std::string askGitHub()
{
    std::string body;
    HINTERNET session = WinHttpOpen(L"Dorgenark-Setup", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session)
        return body;
    WinHttpSetTimeouts(session, 8000, 8000, 8000, 8000);
    HINTERNET connect = WinHttpConnect(session, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET request = connect ? WinHttpOpenRequest(connect, L"GET", L"/repos/DahSidiAbdallah/dorgenark/releases?per_page=10", nullptr,
                                                     WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                                : nullptr;
    if (request && WinHttpSendRequest(request, L"Accept: application/vnd.github+json\r\n", static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(request, nullptr))
    {
        DWORD status = 0, size = sizeof status, got = 0;
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                            WINHTTP_NO_HEADER_INDEX);
        char block[8192];
        while (status == 200 && body.size() < (4u << 20) && WinHttpReadData(request, block, sizeof block, &got) && got > 0)
            body.append(block, got);
    }
    for (HINTERNET handle : {request, connect, session})
        if (handle)
            WinHttpCloseHandle(handle);
    return body;
}

// ---- The work ----------------------------------------------------------------------------------

enum class Job
{
    None,
    Install,
    Update,
    European,
    Undub,
    Copy
};

// A script running hidden: its output line by line, and it and all it started ended by stop().
class Worker
{
public:
    bool start(HWND window, const std::wstring &command, const std::wstring &folder)
    {
        SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
        HANDLE read = nullptr, write = nullptr;
        if (!CreatePipe(&read, &write, &inherit, 0))
            return false;
        SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
        HANDLE nothing = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
        STARTUPINFOW info{};
        info.cb = sizeof info;
        info.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        info.wShowWindow = SW_HIDE;
        info.hStdInput = nothing;
        info.hStdOutput = info.hStdError = write;
        PROCESS_INFORMATION process{};
        std::wstring line = command;
        SetEnvironmentVariableW(L"RG_SETUP_WINDOW", L"1");
        const BOOL started = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
                                            folder.c_str(), &info, &process);
        CloseHandle(write);
        CloseHandle(nothing);
        if (!started)
        {
            CloseHandle(read);
            return false;
        }
        m_group = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(m_group, JobObjectExtendedLimitInformation, &limit, sizeof limit);
        AssignProcessToJobObject(m_group, process.hProcess);
        ResumeThread(process.hThread);
        CloseHandle(process.hThread);
        {
            const std::lock_guard<std::mutex> lock(m_mutex);
            m_lines.clear();
        }
        if (m_reader.joinable())
            m_reader.join();
        m_reader = std::thread([this, window, read, handle = process.hProcess] {
            std::string line;
            char block[4096];
            DWORD got = 0;
            const auto end = [&] {
                if (!line.empty())
                {
                    const std::lock_guard<std::mutex> lock(m_mutex);
                    m_lines.push_back(line);
                }
                line.clear();
            };
            while (ReadFile(read, block, sizeof block, &got, nullptr) && got > 0)
            {
                for (DWORD i = 0; i < got; ++i)
                    if (block[i] == '\n' || block[i] == '\r')
                        end();
                    else
                        line += block[i];
                PostMessageW(window, kOutput, 0, 0);
            }
            end();
            CloseHandle(read);
            WaitForSingleObject(handle, INFINITE);
            DWORD code = 1;
            GetExitCodeProcess(handle, &code);
            CloseHandle(handle);
            PostMessageW(window, kEnded, code, 0);
        });
        return true;
    }

    std::vector<std::string> take()
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        return std::exchange(m_lines, {});
    }

    void stop()
    {
        if (m_group)
            TerminateJobObject(m_group, 1);
    }

    void ended()
    {
        if (m_reader.joinable())
            m_reader.join();
        if (m_group)
            CloseHandle(m_group);
        m_group = nullptr;
    }

private:
    HANDLE m_group = nullptr;
    std::thread m_reader;
    std::mutex m_mutex;
    std::vector<std::string> m_lines;
};

// ---- The window --------------------------------------------------------------------------------

enum class Page
{
    Game,
    Update,
    Extras,
    About
};
constexpr int kPages = 4;
constexpr const wchar_t *kPageNames[] = {L"Game", L"Update", L"Extras", L"About"};
constexpr Icon kPageIcons[] = {Icon::Play, Icon::Update, Icon::Crown, Icon::Info};

// The panel and its rows, as the launcher has them.
constexpr float kPanelX = 84.0f, kPanelY = 64.0f, kPanelHigh = 366.0f, kPanelWide = 403.0f + (kWide - 640.0f) * 0.4f;
constexpr float kRowTop = 32.0f, kRowHigh = 30.0f, kButtonWide = 70.0f, kButtonHigh = 22.0f;
constexpr float kInLeft = kPanelX + 31.0f, kInRight = kPanelX + kPanelWide - 31.0f;
constexpr float kFirst = kPanelX + kPanelWide - 184.0f, kSecond = kPanelX + kPanelWide - 104.0f;
constexpr int kSlots = 10;

struct Choice
{
    std::wstring word;
    bool lit = true;
    std::function<void()> press;
};
struct Row
{
    std::wstring name, hint;
    std::vector<Choice> choices; // one button on the right, or two
    bool gold = false;
};
// What the panel shows: words above the rows, the rows, and a text that scrolls below them.
struct View
{
    std::wstring caption;
    int first = 0; // the rows' first slot
    std::function<void(const Canvas &)> head;
    std::vector<Row> rows;
    std::vector<std::string> notes;
    std::wstring noNotes;
};

struct Spot
{
    RectF at; // in units
    std::function<void()> press;
    int row = -1, choice = 0;
    bool button = false; // one of a row's buttons, not the row around them
};

class Window
{
public:
    Folder folder;
    HWND hwnd = nullptr;
    Page page = Page::Game;
    Job job = Job::None;    // under way
    Job failed = Job::None; // stopped, its reason in progress.problem()
    Job done = Job::None;
    Progress progress;
    std::string lastLine;
    std::wstring iso, copyTo, otherIso, isoProblem;
    bool shortcut = true, asksToStop = false, waitsForGame = false, stopped = false, updateAtOnce = false;
    enum class Check
    {
        Asking,
        Failed,
        Same,
        Newer
    } check = Check::Asking;
    Release release;
    ULONGLONG started = 0u;
    float scale = 648.0f / kHigh; // pixels a unit of height
    Sheets sheets = ownSheets();

    void create(HINSTANCE instance);
    void paint(Graphics &g);
    void look();
    void askForReleases();
    void begin(Job what);
    // Reads the game's own pictures from the disc in hand, once.
    void readLook(bool wait);
    LRESULT message(UINT message, WPARAM w, LPARAM l);
    bool working() const { return job != Job::None; }
    void takeIso(const std::wstring &path);
    void choose(int row) { m_row = row; }
    // Where the mouse lies already chooses nothing: only moving it does.
    void mouseLies()
    {
        GetCursorPos(&m_last);
        ScreenToClient(hwnd, &m_last);
    }
    ~Window()
    {
        if (m_reader.joinable())
            m_reader.join();
    }

private:
    Worker m_worker;
    std::vector<Spot> m_spots;
    int m_row = 0, m_choice = 0, m_rows = 0, m_hoverPage = -1, m_hoverSpot = -1;
    int m_hoverRow = -1, m_hoverChoice = -1; // the row's button under the mouse
    std::vector<int> m_choices; // how many each row has
    float m_rowShown = -1.0f, m_handX = -1.0f, m_handY = -1.0f;
    bool m_mouse = false, m_padInHand = false;
    float m_scroll = 0.0f, m_scrollMost = 0.0f;
    std::unique_ptr<Bitmap> m_back;
    Page m_backPage = Page::Game;
    std::wstring m_backTitle;
    std::unique_ptr<Image> m_wordmark, m_ship;
    std::vector<IStream *> m_streams;
    WORD m_pad = 0;
    POINT m_last{-1, -1};
    HCURSOR m_hand = nullptr;
    std::thread m_reader;
    bool m_lookRead = false, m_reading = false;

    void refresh()
    {
        if (hwnd)
            InvalidateRect(hwnd, nullptr, FALSE);
    }
    std::unique_ptr<Image> picture(int id);
    void background(Graphics &g, const std::wstring &title);
    void porthole(const Canvas &c);
    void makeHand();
    View view();
    View gameView();
    View updateView();
    View extrasView();
    View aboutView();
    View workView();
    View resultView();
    void drawRows(const Canvas &c, const View &view);
    void drawNotes(const Canvas &c, const View &view, float top);
    void open(const std::wstring &what) { ShellExecuteW(hwnd, L"open", what.c_str(), nullptr, nullptr, SW_SHOW); }

    void chooseIso(std::wstring &into, const wchar_t *title);
    void extra(Job what);
    void play();
    void makeShortcut();
    void openLog();
    void close();
    void ended(DWORD code);
    void key(WPARAM key);
    void pad();
    void turnTo(int page);
    void press();
};

std::unique_ptr<Image> Window::picture(int id)
{
    HRSRC found = FindResourceW(nullptr, MAKEINTRESOURCEW(id), RT_RCDATA);
    HGLOBAL loaded = found ? LoadResource(nullptr, found) : nullptr;
    if (!loaded)
        return nullptr;
    const DWORD size = SizeofResource(nullptr, found);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, size);
    std::memcpy(GlobalLock(memory), LockResource(loaded), size);
    GlobalUnlock(memory);
    IStream *stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(memory, TRUE, &stream)))
        return nullptr;
    m_streams.push_back(stream); // GDI+ reads it as it draws
    auto image = std::make_unique<Image>(stream);
    return image->GetLastStatus() == Ok ? std::move(image) : nullptr;
}

// The launcher's round window, with the ship where the launcher shows the game going on, and the logo under it.
void Window::porthole(const Canvas &c)
{
    const float left = kPanelX + kPanelWide + 10.0f, room = kWide - left - 8.0f, k = std::min(room / 302.0f, 0.62f);
    const float w = 302.0f * k, h = 320.0f * k, x = left + (room - w) * 0.5f, y = 74.0f;
    const RectF shade = c.at(x + 5.0f, y + 7.0f, w, h), glass = c.at(x + w * 0.5f - 129.0f * k, y + h * 0.5f - 137.0f * k, 258.0f * k, 274.0f * k);
    const SolidBrush under(Color(70, 20, 14, 10));
    c.g.FillEllipse(&under, shade);
    GraphicsPath pane;
    pane.AddEllipse(glass);
    // The ship's picture is on paper, which fills the glass.
    const SolidBrush paper(Color(240, 233, 214));
    c.g.FillPath(&paper, &pane);
    c.g.SetClip(&pane);
    if (m_ship)
    {
        const float side = glass.Width * 1.03f;
        c.g.DrawImage(m_ship.get(), RectF(glass.X + (glass.Width - side) * 0.5f, glass.Y + (glass.Height - side) * 0.5f, side, side));
    }
    PathGradientBrush depth(&pane); // the ring's shadow on it
    const Color none(0, 0, 0, 0), dark(120, 30, 20, 12), colors[] = {dark, none, none};
    REAL places[] = {0.0f, 0.12f, 1.0f};
    depth.SetInterpolationColors(colors, places, 3);
    c.g.FillPath(&depth, &pane);
    c.g.ResetClip();
    c.ring(x, y, k);
    if (m_wordmark)
    {
        const float wide = room - 8.0f;
        RectF r = c.at(left + 4.0f, y + h + 14.0f, wide, 0.0f);
        r.Height = r.Width * static_cast<float>(m_wordmark->GetHeight()) / static_cast<float>(m_wordmark->GetWidth());
        c.g.DrawImage(m_wordmark.get(), r);
    }
}

// A picture as it is, over all there was.
void copy(Graphics &g, Bitmap &picture)
{
    const InterpolationMode before = g.GetInterpolationMode();
    g.SetInterpolationMode(InterpolationModeNearestNeighbor);
    g.SetCompositingMode(CompositingModeSourceCopy);
    g.DrawImage(&picture, 0, 0, static_cast<INT>(picture.GetWidth()), static_cast<INT>(picture.GetHeight()));
    g.SetCompositingMode(CompositingModeSourceOver);
    g.SetInterpolationMode(before);
}

void Window::background(Graphics &g, const std::wstring &title)
{
    if (m_streams.empty())
    {
        m_wordmark = picture(2);
        m_ship = picture(3);
    }
    if (m_back && m_backPage == page && m_backTitle == title)
    {
        copy(g, *m_back);
        return;
    }
    m_back = std::make_unique<Bitmap>(static_cast<INT>(std::lround(kWide * kShape * scale)), static_cast<INT>(std::lround(kHigh * scale)), PixelFormat32bppPARGB);
    m_backPage = page;
    m_backTitle = title;
    Graphics back(m_back.get());
    back.SetSmoothingMode(SmoothingModeAntiAlias);
    back.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    back.SetPixelOffsetMode(PixelOffsetModeHalf);
    back.SetTextRenderingHint(TextRenderingHintAntiAlias);
    const Canvas c{back, sheets, scale};
    c.map();
    c.rail(8);
    for (int i = 0; i < kPages; ++i)
        if (i != static_cast<int>(page))
            c.icon(kPageIcons[i], 9.0f, 78.0f + 39.0f * static_cast<float>(i), 32.0f, false);
    c.icon(kPageIcons[static_cast<int>(page)], 50.0f, 15.0f, 38.0f, true);
    c.plate(title);
    c.panel(kPanelX, kPanelY, kPanelWide, kPanelHigh);
    porthole(c);
    copy(g, *m_back);
}

// ---- The pages ----------------------------------------------------------------------------------

std::wstring gigabytes(uint64_t bytes)
{
    return std::to_wstring(bytes >> 30) + L" GB";
}

View Window::view()
{
    if (asksToStop && working())
    {
        View v;
        v.caption = L"Stop";
        v.first = 3;
        v.head = [](const Canvas &c) {
            c.fitted(kInLeft, kPanelY + 60.0f, kInRight - kInLeft, L"Stop now?", kGold, 28.0f, 1);
            c.wrapped(kInLeft + 20.0f, kPanelY + 82.0f, kInRight - kInLeft - 40.0f, L"What is done is kept.", kLetter, 20.0f, true, 1);
        };
        v.rows = {{L"Keep Going", L"Back to the work.", {{L"Go On", true, [this] {
                       asksToStop = false;
                       m_row = 0;
                   }}}},
                  {L"Stop", L"It goes on from there next time.", {{L"Stop", true, [this] {
                       asksToStop = false;
                       stopped = true;
                       m_worker.stop();
                   }}}}};
        return v;
    }
    if (working())
        return workView();
    if (failed != Job::None || done != Job::None)
        return resultView();
    return page == Page::Game ? gameView() : page == Page::Update ? updateView() : page == Page::Extras ? extrasView() : aboutView();
}

View Window::gameView()
{
    View v;
    v.caption = folder.installed ? L"Game" : L"Install";
    const std::wstring version = wide(folder.version);
    const auto openFolder = Choice{L"Open", true, [this] { open(folder.root); }};
    if (!folder.problem.empty() && !folder.installed)
    {
        v.first = 6;
        v.head = [this](const Canvas &c) {
            c.fitted(kInLeft, kPanelY + 52.0f, kInRight - kInLeft, L"The game cannot be installed here yet", kGold, 24.0f, 1);
            c.wrapped(kInLeft + 14.0f, kPanelY + 76.0f, kInRight - kInLeft - 28.0f, folder.problem, kLetter, 20.0f);
        };
        v.rows = {{L"Look Again", L"After you moved the folder or made room.", {{L"Look", true, [this] { look(); }}}}, {L"Game Folder", folder.root, {openFolder}}};
        return v;
    }
    if (folder.installed)
    {
        const bool newer = check == Check::Newer;
        v.rows.push_back({L"Rogue Galaxy", version.empty() ? L"Installed and ready." : L"Version " + version + L", installed and ready.", {{L"Play", true, [this] { play(); }}}});
        v.rows.push_back({folder.unfinished ? L"An Update Did Not Finish" : newer ? L"Version " + wide(rg::setup::versionName(release.tag)) + L" Is Out" : L"Updates",
                          folder.unfinished           ? L"It goes on from where it stopped."
                          : newer                     ? L"Downloads and installs it right here."
                          : folder.launcher           ? L"RecompLauncher keeps this copy up to date."
                          : folder.git                ? L"A copy of the source is updated with git."
                          : check == Check::Asking    ? L"Looking for a new version..."
                          : check == Check::Failed    ? L"GitHub could not be reached."
                                                      : L"You have the newest version.",
                          {{newer ? folder.unfinished ? L"Go On" : L"Update" : L"Show", true, [this, newer] {
                                turnTo(static_cast<int>(Page::Update));
                                if (newer)
                                    begin(Job::Update);
                            }}},
                          newer});
        v.rows.push_back({L"Desktop Shortcut", L"Starts the game from the desktop.", {{L"Make", true, [this] {
                               makeShortcut();
                               MessageBeep(MB_OK);
                           }}}});
        v.rows.push_back({L"Game Folder", folder.root, {openFolder}});
        return v;
    }
    const bool ready = folder.disc || (!iso.empty() && isoProblem.empty());
    if (folder.disc)
        v.rows.push_back({L"Disc", L"Already unpacked in this folder.", {}});
    else
    {
        const size_t slash = iso.find_last_of(L"\\/");
        v.rows.push_back({L"Disc Image", !isoProblem.empty() ? isoProblem : iso.empty() ? L"Your own Rogue Galaxy (USA) .iso file." : iso.substr(slash == std::wstring::npos ? 0 : slash + 1),
                          {{iso.empty() ? L"Choose" : L"Change", true, [this] {
                                std::wstring path;
                                chooseIso(path, L"Choose your Rogue Galaxy (USA) disc image");
                                if (!path.empty())
                                    takeIso(path);
                            }}},
                          !isoProblem.empty()});
    }
    v.rows.push_back({L"Game Folder", folder.root + L"  (" + gigabytes(folder.free) + L" free)", {openFolder}});
    v.rows.push_back({L"Desktop Shortcut", L"Made when the install is done.", {{L"On", shortcut, [this] { shortcut = true; }}, {L"Off", !shortcut, [this] { shortcut = false; }}}});
    v.rows.push_back({L"Install the Game", ready ? L"Built on your PC: 20 minutes to an hour." : L"Choose your disc image first.", {{L"Install", ready, [this, ready] {
                           if (ready)
                               begin(Job::Install);
                           else
                           {
                               m_row = 0;
                               MessageBeep(MB_ICONWARNING);
                           }
                       }}}});
    return v;
}

View Window::updateView()
{
    View v;
    v.caption = L"Update";
    if (waitsForGame)
    {
        v.first = 6;
        v.head = [](const Canvas &c) {
            c.fitted(kInLeft, kPanelY + 66.0f, kInRight - kInLeft, L"The game is still running", kGold, 26.0f, 1);
            c.wrapped(kInLeft + 24.0f, kPanelY + 96.0f, kInRight - kInLeft - 48.0f, L"Save, then close the game.\nThis goes on by itself after that.", kLetter, 21.0f, true, 1);
        };
        v.rows = {{L"Not Now", L"The game stays as it is.", {{L"Back", true, [this] { waitsForGame = false; }}}}};
        return v;
    }
    const bool newer = check == Check::Newer;
    const std::wstring now = folder.version.empty() ? L"unknown" : wide(folder.version);
    if (folder.launcher || folder.git || !folder.installed)
        v.rows = {{L"Version " + now, folder.launcher ? L"RecompLauncher keeps this copy up to date." : !folder.installed ? L"Install the game first." : L"A copy of the source is updated with git.", {}}};
    else if (newer)
        v.rows = {{folder.unfinished ? L"An Update Did Not Finish" : L"Version " + wide(rg::setup::versionName(release.tag)) + L" Is Out",
                   L"You have " + now + (release.size ? L". The download is " + std::to_wstring((release.size + 524288u) >> 20) + L" MB." : L"."),
                   {{folder.unfinished ? L"Go On" : L"Update", true, [this] { begin(Job::Update); }}},
                   true}};
    else
        v.rows = {{L"Version " + now,
                   check == Check::Asking ? L"Looking for a new version..." : check == Check::Failed ? L"GitHub could not be reached." : L"You have the newest version.",
                   {{L"Look", check != Check::Asking, [this] {
                         if (check != Check::Asking)
                             askForReleases();
                     }}}}};
    v.notes = rg::setup::plainNotes(release.notes);
    v.noNotes = check == Check::Failed ? L"Check the internet connection, then look again." : L"What is new shows here.";
    return v;
}

View Window::extrasView()
{
    View v;
    v.caption = L"Extras";
    const auto add = [this](Job what, bool have) {
        return Choice{have ? L"Again" : L"Add", folder.installed, [this, what] {
                          if (folder.installed)
                              extra(what);
                          else
                              MessageBeep(MB_ICONWARNING);
                      }};
    };
    const std::wstring first = L"Install the game first.", added = L"Added: Settings > Language in the game.";
    v.rows = {{L"Japanese Voices", !folder.installed ? first : folder.undub ? added : L"From your Japanese Director's Cut disc (SCPS-17013).", {add(Job::Undub, folder.undub)}},
              {L"European Texts", !folder.installed ? first : folder.european ? added : L"French, German, Spanish, Italian: SCES-54552.", {add(Job::European, folder.european)}},
              {L"Copy for Another PC", !folder.installed ? first : L"The game, ready to play there: 6.5 GB or more.", {add(Job::Copy, false)}}};
    v.rows[2].choices[0].word = L"Make";
    return v;
}

View Window::aboutView()
{
    View v;
    v.caption = L"About";
    v.rows = {{L"Dorgenark" + (folder.version.empty() ? L"" : L" " + wide(folder.version)), L"An unofficial PC port. No game files come with it.", {}},
              {L"Project Page", L"News, the guide and every version.", {{L"Open", true, [this] { open(L"https://github.com/DahSidiAbdallah/dorgenark"); }}}},
              {L"Get Help", L"Tell us what went wrong.", {{L"Open", true, [this] { open(L"https://github.com/DahSidiAbdallah/dorgenark/issues"); }}}},
              {L"Install Log", L"What the last install or update did.", {{L"Open", true, [this] { openLog(); }}}},
              {L"Rogue Galaxy Recompiled", L"By victor-takai: Dorgenark is built on it.", {{L"Open", true, [this] { open(L"https://github.com/victor-takai/rogue-galaxy-recomp"); }}}}};
    return v;
}

View Window::workView()
{
    View v;
    v.caption = job == Job::Install ? L"Install" : job == Job::Update ? L"Update" : L"Extras";
    v.first = 7;
    v.head = [this](const Canvas &c) {
        const float room = kInRight - kInLeft, left = kInLeft + 10.0f, wideBar = room - 20.0f, y = kPanelY;
        const float part = std::clamp(progress.done(), 0.0f, 0.99f);
        c.fitted(kInLeft, y + 62.0f, room, wide(progress.label()), kGold, 27.0f, 1);
        c.bar("Sys_01a", left, y + 86.0f, wideBar, 26.0f, 0.0f, 26.0f, 80.0f, 24.0f, 14.0f);
        if (part > 0.0f)
            c.bar("Sys_01a", left, y + 86.0f, std::max(18.0f, wideBar * part), 26.0f, 0.0f, 0.0f, 80.0f, 24.0f, 14.0f);
        c.fitted(left, y + 99.0f, wideBar, std::to_wstring(static_cast<int>(part * 100.0f)) + L"%", kLetter, 20.0f, 1);
        const ULONGLONG minutes = started ? (GetTickCount64() - started) / 60000u : 0u;
        c.fitted(left, y + 126.0f, wideBar, minutes == 0u ? L"Just started" : std::to_wstring(minutes) + (minutes == 1u ? L" minute so far" : L" minutes so far"), kCaption, 18.0f, 1);
        c.fitted(left, y + 148.0f, wideBar, wide(lastLine), kLetterDim, 13.0f, 1);
        c.wrapped(left, y + 168.0f, wideBar,
                  job == Job::Install  ? L"This takes 20 minutes to an hour.\nYou can use your PC meanwhile."
                  : job == Job::Update ? L"A few minutes, or longer after a big change.\nYour saves and settings stay as they are."
                                       : L"You can use your PC meanwhile.",
                  kLetter, 19.0f, true, 1);
    };
    v.rows = {{L"Stop", L"What is done is kept.", {{L"Stop", true, [this] {
                   asksToStop = true;
                   m_row = 0;
               }}}}};
    return v;
}

View Window::resultView()
{
    View v;
    const auto back = [this] {
        failed = done = Job::None;
        m_row = 0;
        look();
    };
    if (failed != Job::None)
    {
        v.caption = failed == Job::Install ? L"Install" : failed == Job::Update ? L"Update" : L"Extras";
        v.first = 5;
        v.head = [this](const Canvas &c) {
            c.fitted(kInLeft, kPanelY + 48.0f, kInRight - kInLeft, stopped ? L"Stopped" : L"It could not finish", kGold, 26.0f, 1);
            const std::string why = stopped                      ? "What is done is kept."
                                    : progress.problem().empty() ? "It stopped while: " + progress.label() + "."
                                                                 : rg::setup::forTheWindow(progress.problem());
            // Smaller letters for a long reason.
            float size = 20.0f;
            while (size > 12.0f && c.wrapped(0.0f, 0.0f, kInRight - kInLeft - 20.0f, wide(why), kLetter, size, false) > 112.0f)
                size -= 1.0f;
            c.wrapped(kInLeft + 10.0f, kPanelY + 68.0f, kInRight - kInLeft - 20.0f, wide(why), kLetter, size, true, stopped ? 1 : 0);
        };
        v.rows = {{stopped ? L"Go On" : L"Try Again", L"It goes on from where it stopped.", {{stopped ? L"Go On" : L"Again", true, [this] { begin(failed); }}}},
                  {L"Install Log", L"Everything it did, in a text file.", {{L"Open", true, [this] { openLog(); }}}},
                  {L"Not Now", L"Back to the start.", {{L"Back", true, back}}}};
        return v;
    }
    v.caption = done == Job::Install ? L"Install" : done == Job::Update ? L"Update" : L"Extras";
    v.first = 6;
    v.head = [this](const Canvas &c) {
        const std::wstring head = done == Job::Install ? L"The game is ready!" : done == Job::Update ? L"Updated to " + wide(folder.version) : done == Job::Copy ? L"The copy is ready" : L"Added";
        const std::wstring about = done == Job::Install    ? L"F1, or Menu + View, opens the settings."
                                   : done == Job::Update   ? L"Your saves and settings are as you left them."
                                   : done == Job::Undub    ? L"Settings > Language in the game turns the Japanese voices on, from the next start."
                                   : done == Job::European ? L"Settings > Language in the game has the four languages now."
                                                           : L"It is in " + copyTo + L". Copy that folder to the other PC and start Dorgenark there.";
        c.fitted(kInLeft, kPanelY + 74.0f, kInRight - kInLeft, head, kGold, 31.0f, 1);
        c.wrapped(kInLeft + 16.0f, kPanelY + 108.0f, kInRight - kInLeft - 32.0f, about, kLetter, 20.0f, true, 1);
    };
    v.rows = {{L"Rogue Galaxy", L"Starts the game and closes this window.", {{L"Play", true, [this] { play(); }}}}, {L"Not Now", L"Back to the start.", {{L"Back", true, back}}}};
    return v;
}

// ---- Drawing them -------------------------------------------------------------------------------

void Window::drawRows(const Canvas &c, const View &view)
{
    m_rows = static_cast<int>(view.rows.size());
    m_choices.clear();
    for (const Row &row : view.rows)
        m_choices.push_back(static_cast<int>(row.choices.size()));
    m_row = std::clamp(m_row, 0, std::max(m_rows - 1, 0));
    m_choice = std::clamp(m_choice, 0, std::max(m_rows > 0 ? m_choices[static_cast<size_t>(m_row)] - 1 : 0, 0));
    const float target = static_cast<float>(m_row);
    if (m_rowShown < 0.0f || !hwnd)
        m_rowShown = target;
    // It slides to the chosen row, as the launcher's.
    m_rowShown += (target - m_rowShown) * 0.5f;
    if (std::fabs(target - m_rowShown) < 0.02f)
        m_rowShown = target;
    if (hwnd)
    {
        if (m_rowShown != target)
            SetTimer(hwnd, 4, 15, nullptr);
        else
            KillTimer(hwnd, 4);
    }
    const float top = kPanelY + kRowTop + kRowHigh * static_cast<float>(view.first);
    const bool notes = !view.notes.empty() || !view.noNotes.empty();
    const int last = notes ? view.first + m_rows + 1 : kSlots - 1;
    for (int slot = std::max(view.first - 1, 0); slot < last; ++slot)
    {
        const float y = kPanelY + kRowTop + 27.0f + kRowHigh * static_cast<float>(slot);
        c.piece("Itm_01", kInLeft, y, 10.0f, 5.0f, 30.0f, 30.0f, 10.0f, 6.0f);
        c.piece("Itm_01", kInLeft + 10.0f, y, kInRight - kInLeft - 20.0f, 5.0f, 40.0f, 30.0f, 8.0f, 6.0f);
        c.piece("Itm_01", kInRight - 10.0f, y, 10.0f, 5.0f, 48.0f, 30.0f, 10.0f, 6.0f);
    }
    if (m_rows == 0)
        return;
    c.piece("topmenu_05a", kInLeft, top + 0.5f + kRowHigh * m_rowShown, kInRight - kInLeft, 26.5f, 53.0f, 31.0f, 74.0f, 22.0f, 0.88f);
    PointF hand(-1.0f, -1.0f);
    for (int index = 0; index < m_rows; ++index)
    {
        const Row &row = view.rows[static_cast<size_t>(index)];
        const float y = top + kRowHigh * static_cast<float>(index + (index > m_row ? 1 : 0)), middle = y + 13.5f;
        const int count = static_cast<int>(row.choices.size());
        const float buttons = count == 2 ? kFirst : count == 1 ? kSecond : kInRight - 6.0f;
        c.fitted(kInLeft + 5.0f, middle, buttons - kInLeft - 12.0f, row.name, row.gold ? kGold : kLetter, kTextSize);
        // With one button the whole row is it, as in the launcher.
        m_spots.push_back({RectF(kInLeft, y, kInRight - kInLeft, 28.0f), count == 1 ? row.choices[0].press : nullptr, index, 0, count == 1});
        for (int i = 0; i < count; ++i)
        {
            const Choice &choice = row.choices[static_cast<size_t>(i)];
            const float x = count == 2 && i == 0 ? kFirst : kSecond;
            const bool over = m_mouse && m_hoverRow == index && m_hoverChoice == i;
            c.bar("Sys_01a", x, middle - kButtonHigh * 0.5f, kButtonWide, kButtonHigh, 0.0f, choice.lit ? 0.0f : 26.0f, 80.0f, 24.0f, 14.0f, choice.lit || over ? 1.0f : 0.86f);
            c.fitted(x + 4.0f, middle, kButtonWide - 8.0f, choice.word, choice.lit || over ? kLetter : kLetterDim, 19.0f, 1);
            m_spots.push_back({RectF(x, y, kButtonWide, 28.0f), choice.press, index, i, true});
            if (index == m_row && i == m_choice)
                hand = PointF(x + 53.0f, middle + 5.0f);
        }
    }
    const Row &row = view.rows[static_cast<size_t>(m_row)];
    const float middle = top + kRowHigh * (m_rowShown + 1.0f) + 13.0f, left = kInLeft + 12.0f, room = kInRight - kInLeft - 18.0f;
    c.bar("Sys_01a", left, middle - 12.0f, room, 24.0f, 0.0f, 26.0f, 80.0f, 24.0f, 14.0f);
    c.fitted(left + 10.0f, middle, room - 20.0f, row.hint, kLetter, 20.0f, 1);
    // Choosing a row from above moves it up one place and leaves this line under the mouse:
    // the line is the row's too, so that a click still does what it was meant for.
    const float lineY = top + kRowHigh * static_cast<float>(m_row + 1);
    const int count = static_cast<int>(row.choices.size());
    m_spots.push_back({RectF(kInLeft, lineY, kInRight - kInLeft, 28.0f), count == 1 ? row.choices[0].press : nullptr, m_row, 0, count == 1});
    for (int i = 0; i < count && count > 1; ++i)
        m_spots.push_back({RectF(i == 0 ? kFirst : kSecond, lineY, kButtonWide, 28.0f), row.choices[static_cast<size_t>(i)].press, m_row, i, true});
    if (notes)
        drawNotes(c, view, top + kRowHigh * static_cast<float>(m_rows + 1) + 6.0f);
    // The game's arrow on the chosen button; the mouse has its own.
    if (!m_mouse && hand.X >= 0.0f)
    {
        // It glides there, as the launcher's.
        const auto glide = [this](float &at, float to) {
            at = at < 0.0f || !hwnd || std::fabs(to - at) < 0.5f ? to : at + (to - at) * 0.5f;
        };
        glide(m_handX, hand.X);
        glide(m_handY, hand.Y);
        if (hwnd && (m_handX != hand.X || m_handY != hand.Y))
            SetTimer(hwnd, 4, 15, nullptr);
        c.piece("topmenu_07a", m_handX, m_handY, 24.0f, 28.0f, 0.0f, 0.0f, 26.0f, 28.0f);
    }
}

// What is new, on the slate under the row; it scrolls.
void Window::drawNotes(const Canvas &c, const View &view, float top)
{
    const float foot = kPanelY + kPanelHigh - 34.0f, room = kInRight - kInLeft - 22.0f, high = foot - top;
    if (view.notes.empty())
    {
        m_scrollMost = 0.0f;
        c.fitted(kInLeft, top + high * 0.45f, kInRight - kInLeft, view.noNotes, kLetterDim, 18.0f, 1);
        return;
    }
    c.g.SetClip(c.at(kInLeft - 2.0f, top, kInRight - kInLeft + 4.0f, high));
    float y = top + 2.0f - m_scroll;
    for (const std::string &line : view.notes)
    {
        if (line.empty())
        {
            y += 5.0f;
            continue;
        }
        const bool heading = line[0] == '\x01';
        const float size = heading ? 19.0f : 17.0f;
        const std::wstring words = wide(heading ? line.substr(1) : line);
        const float tall = c.wrapped(0.0f, 0.0f, room, words, kLetter, size, false);
        if (y + tall > top && y < foot)
            c.wrapped(kInLeft + 6.0f, y, room, words, heading ? kCaption : kLetter, size);
        y += tall + 3.0f;
    }
    c.g.ResetClip();
    m_scrollMost = std::max(0.0f, y + m_scroll - top - high + 6.0f);
    m_scroll = std::clamp(m_scroll, 0.0f, m_scrollMost);
    if (m_scrollMost <= 0.0f)
        return;
    const float x = kInRight - 9.0f, part = std::max(24.0f, high * high / (high + m_scrollMost)), from = (high - part) * m_scroll / m_scrollMost;
    c.piece("Itm_04a", x, top, 10.0f, 8.0f, 84.0f, 0.0f, 10.0f, 8.0f);
    c.piece("Itm_04a", x, top + 8.0f, 10.0f, high - 16.0f, 84.0f, 8.0f, 10.0f, 8.0f);
    c.piece("Itm_04a", x, foot - 8.0f, 10.0f, 8.0f, 84.0f, 16.0f, 10.0f, 8.0f);
    c.piece("Itm_04a", x + 1.0f, top + from, 8.0f, 6.0f, 94.0f, 0.0f, 8.0f, 6.0f);
    c.piece("Itm_04a", x + 1.0f, top + from + 6.0f, 8.0f, part - 12.0f, 94.0f, 6.0f, 8.0f, 8.0f);
    c.piece("Itm_04a", x + 1.0f, top + from + part - 6.0f, 8.0f, 6.0f, 94.0f, 14.0f, 8.0f, 6.0f);
}

void Window::paint(Graphics &g)
{
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    const View shown = view();
    background(g, page == Page::Game && !folder.installed ? L"Install" : kPageNames[static_cast<int>(page)]);
    const Canvas c{g, sheets, scale};
    m_spots.clear();
    m_scrollMost = 0.0f;

    for (int i = 0; i < kPages; ++i)
    {
        const float y = 78.0f + 39.0f * static_cast<float>(i);
        if (i == static_cast<int>(page))
            continue;
        if (i == m_hoverPage)
            c.icon(kPageIcons[i], 9.0f, y, 32.0f, true);
        if (i == static_cast<int>(Page::Update) && check == Check::Newer) // something waits there
        {
            const RectF dot = c.at(33.0f, y - 1.0f, 9.0f, 9.0f);
            const SolidBrush gold(kGold), under(Color(40, 24, 14));
            g.FillEllipse(&under, RectF(dot.X - 2.0f, dot.Y - 2.0f, dot.Height + 4.0f, dot.Height + 4.0f));
            g.FillEllipse(&gold, RectF(dot.X, dot.Y, dot.Height, dot.Height));
        }
        m_spots.push_back({RectF(8.0f, y, 34.0f, 34.0f), [this, i] { turnTo(i); }, -1, i});
    }
    // Which page, between the buttons that turn them.
    const bool pad = m_padInHand;
    const Color chalk(232, 236, 240);
    const std::wstring before = pad ? L"LB" : L"Q", after = pad ? L"RB" : L"E",
                       where = (m_hoverPage >= 0 ? kPageNames[m_hoverPage] : L"Page") + std::wstring(L" ") +
                               std::to_wstring((m_hoverPage >= 0 ? m_hoverPage : static_cast<int>(page)) + 1) + L"/" + std::to_wstring(kPages);
    const float right = kPanelX + kPanelWide, wideAfter = c.chip(0, 0, after, 19.0f, false, chalk, false), wideBefore = c.chip(0, 0, before, 19.0f, false, chalk, false);
    const float xAfter = right - wideAfter - 4.0f, xText = xAfter - c.textWidth(where, 20.0f) - 7.0f, xBefore = xText - wideBefore - 7.0f;
    c.chip(xBefore, 34.0f, before, 19.0f, true, chalk, false);
    c.chip(xAfter, 34.0f, after, 19.0f, true, chalk, false);
    c.text(xText, 34.0f, where, kLetter, 20.0f);
    m_spots.push_back({RectF(xBefore - 3.0f, 22.0f, wideBefore + 6.0f, 24.0f), [this] { turnTo(static_cast<int>(page) + kPages - 1); }});
    m_spots.push_back({RectF(xAfter - 3.0f, 22.0f, wideAfter + 6.0f, 24.0f), [this] { turnTo(static_cast<int>(page) + 1); }});

    c.text(kPanelX + 34.0f, kPanelY + 25.0f, shown.caption, kCaption, 15.0f);
    if (shown.head)
        shown.head(c);
    drawRows(c, shown);

    // What the buttons do, along the foot.
    struct Hint
    {
        const wchar_t *button, *what;
        Color color;
    };
    const Hint hints[] = {{pad ? L"A" : L"Enter", L"Choose", pad ? Color(120, 210, 120) : chalk}, {pad ? L"B" : L"Esc", asksToStop ? L"Back" : working() ? L"Stop" : L"Close", pad ? Color(236, 110, 100) : chalk}};
    float x = kWide - 12.0f;
    for (const Hint &hint : hints)
        x -= c.chip(0, 0, hint.button, 17.0f, false, hint.color, pad) + 3.0f + c.textWidth(hint.what, 16.0f) + 12.0f;
    x += 12.0f;
    for (const Hint &hint : hints)
    {
        x += c.chip(x, 438.0f, hint.button, 17.0f, true, hint.color, pad) + 3.0f;
        c.text(x, 438.0f, hint.what, kLetter, 16.0f);
        x += c.textWidth(hint.what, 16.0f) + 12.0f;
    }

    const auto corner = [&](float left, bool cross, std::function<void()> press) {
        const bool over = m_hoverSpot == static_cast<int>(m_spots.size());
        c.goldBox(left, 24.0f, 21.0f, 20.0f, over);
        const RectF r = c.at(left + 6.0f, 24.0f, 9.0f, 20.0f);
        const float my = r.Y + r.Height * 0.5f, half = r.Width * 0.46f;
        Pen pen(kLetter, 1.7f * scale);
        pen.SetStartCap(LineCapRound);
        pen.SetEndCap(LineCapRound);
        const float mx = r.X + r.Width * 0.5f;
        if (cross)
        {
            g.DrawLine(&pen, mx - half, my - half, mx + half, my + half);
            g.DrawLine(&pen, mx - half, my + half, mx + half, my - half);
        }
        else
            g.DrawLine(&pen, mx - half, my, mx + half, my);
        m_spots.push_back({RectF(left, 24.0f, 21.0f, 20.0f), std::move(press)});
    };
    corner(kWide - 58.0f, false, [this] { ShowWindow(hwnd, SW_MINIMIZE); });
    corner(kWide - 31.0f, true, [this] { close(); });
}

// ---- What it does ------------------------------------------------------------------------------

void Window::look()
{
    folder.look();
    readLook(false);
    refresh();
}

void Window::readLook(bool wait)
{
    const std::wstring from = folder.disc ? folder.root + L"\\disc" : isoProblem.empty() ? iso : L"";
    if (m_lookRead || m_reading || from.empty() || !variable(L"RG_SETUP_PLAIN").empty())
        return;
    if (wait)
    {
        if (Sheets found = discSheets(from); !found.empty())
            sheets = std::move(found);
        return;
    }
    m_reading = true;
    if (m_reader.joinable())
        m_reader.join();
    m_reader = std::thread([window = hwnd, from] { PostMessageW(window, kLook, 0, reinterpret_cast<LPARAM>(new Sheets(discSheets(from)))); });
}

// The mouse's arrow, the game's hand of the sheet in use.
void Window::makeHand()
{
    const int w = static_cast<int>(26.0f * kShape * scale), h = static_cast<int>(28.0f * scale);
    Bitmap picture(w, h, PixelFormat32bppARGB);
    {
        Graphics g(&picture);
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        const Canvas c{g, sheets, scale};
        c.piece("topmenu_07a", 0.0f, 0.0f, 24.0f, 28.0f, 0.0f, 0.0f, 26.0f, 28.0f);
    }
    HICON made = nullptr;
    if (picture.GetHICON(&made) != Ok)
        return;
    ICONINFO how{};
    GetIconInfo(made, &how);
    how.fIcon = FALSE;
    how.xHotspot = how.yHotspot = 1;
    const HCURSOR hand = CreateIconIndirect(&how);
    DeleteObject(how.hbmColor);
    DeleteObject(how.hbmMask);
    DestroyIcon(made);
    if (m_hand)
        DestroyCursor(m_hand);
    m_hand = hand;
}

void Window::askForReleases()
{
    check = Check::Asking;
    if (folder.launcher || folder.git)
        return;
    std::thread([window = hwnd] {
        const std::wstring file = variable(L"RG_SETUP_RELEASES");
        PostMessageW(window, kReleases, 0, reinterpret_cast<LPARAM>(new std::string(file.empty() ? askGitHub() : readFile(file))));
    }).detach();
    refresh();
}

void Window::chooseIso(std::wstring &into, const wchar_t *title)
{
    wchar_t file[2048] = L"";
    OPENFILENAMEW ask{};
    ask.lStructSize = sizeof ask;
    ask.hwndOwner = hwnd;
    ask.lpstrFilter = L"Disc images (*.iso)\0*.iso\0All files\0*.*\0";
    ask.lpstrFile = file;
    ask.nMaxFile = 2048;
    ask.lpstrTitle = title;
    ask.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&ask))
        into = file;
}

void Window::takeIso(const std::wstring &path)
{
    iso = path;
    const uint64_t size = fileSize(path);
    isoProblem = folder.isoSize != 0u && size != folder.isoSize ? L"That is not the USA disc (SCUS-97490)." : L"";
    m_row = isoProblem.empty() ? 3 : 0; // on to Install
    if (hwnd)
        readLook(false);
    refresh();
}

std::wstring quoted(const std::wstring &text)
{
    std::wstring out = L"\"" + text;
    // A backslash before the closing quote would take it along.
    for (size_t i = text.size(); i > 0u && text[i - 1u] == L'\\'; --i)
        out += L'\\';
    return out + L"\"";
}

void Window::extra(Job what)
{
    if (what == Job::Copy)
    {
        IFileOpenDialog *dialog = nullptr;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
            return;
        dialog->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        dialog->SetTitle(L"Where should the copy go? A folder named Dorgenark-Portable is made there");
        IShellItem *item = nullptr;
        PWSTR path = nullptr;
        if (SUCCEEDED(dialog->Show(hwnd)) && SUCCEEDED(dialog->GetResult(&item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
        {
            copyTo = path;
            copyTo += copyTo.back() == L'\\' ? L"Dorgenark-Portable" : L"\\Dorgenark-Portable";
            CoTaskMemFree(path);
            begin(what);
        }
        if (item)
            item->Release();
        dialog->Release();
        return;
    }
    otherIso.clear();
    chooseIso(otherIso, what == Job::Undub ? L"Choose your Rogue Galaxy Japanese Director's Cut disc image" : L"Choose your Rogue Galaxy European disc image");
    if (!otherIso.empty())
        begin(what);
}

void Window::begin(Job what)
{
    if (working())
        return;
    m_row = m_choice = 0;
    if ((what == Job::Update || what == Job::Install) && gameRuns(folder.root))
    {
        waitsForGame = true;
        page = Page::Update;
        failed = done = Job::None;
        refresh();
        return;
    }
    waitsForGame = stopped = asksToStop = false;
    failed = done = Job::None;
    progress = Progress();
    lastLine.clear();
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    const std::wstring script = quoted(std::wstring(system) + L"\\WindowsPowerShell\\v1.0\\powershell.exe") + L" -NoProfile -ExecutionPolicy Bypass -File ";
    const std::wstring tools = folder.root + L"\\tools\\install\\";
    std::wstring command;
    if (what == Job::Install)
        command = script + quoted(tools + L"install.ps1") + L" -Yes" + (folder.disc ? L"" : L" -Iso " + quoted(iso));
    else if (what == Job::Update)
    {
        const std::wstring zip = variable(L"RG_SETUP_ZIP");
        command = script + quoted(tools + L"update.ps1") + L" -Root " + quoted(folder.root) + L" -Yes" + (zip.empty() ? L"" : L" -Zip " + quoted(zip));
    }
    else if (what == Job::Copy)
    {
        const std::wstring own = folder.root + L"\\toolchain\\python\\python.exe";
        command = (exists(own) ? quoted(own) : L"python") + L" -u setup.py portable --out " + quoted(copyTo);
    }
    else
        command = script + quoted(tools + (what == Job::Undub ? L"install-undub.ps1" : L"install-european.ps1")) + L" -Iso " + quoted(otherIso);
    progress.name(what == Job::Undub      ? "Copying the voices and movies"
                  : what == Job::European ? "Building the four languages"
                  : what == Job::Copy     ? "Copying the game"
                                          : "Starting");
    started = GetTickCount64();
    if (!m_worker.start(hwnd, command, folder.root))
    {
        failed = what;
        progress.line("!! Windows did not start the installer. An antivirus may have stopped it.");
    }
    else
    {
        job = what;
        SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED); // the PC stays awake
        SetTimer(hwnd, 2, 1000, nullptr);
    }
    refresh();
}

void Window::ended(DWORD code)
{
    const Job what = job;
    job = Job::None;
    m_worker.ended();
    KillTimer(hwnd, 2);
    SetThreadExecutionState(ES_CONTINUOUS);
    asksToStop = false;
    folder.look();
    const bool good = code == 0 && !stopped && (what != Job::Install || folder.installed);
    (good ? done : failed) = what;
    if (good && what == Job::Install && shortcut)
        makeShortcut();
    if (good && what == Job::Update)
        askForReleases();
    m_row = m_choice = 0;
    readLook(false);
    if (GetForegroundWindow() != hwnd)
    {
        FLASHWINFO flash{sizeof flash, hwnd, FLASHW_ALL | FLASHW_TIMERNOFG, 4, 0};
        FlashWindowEx(&flash);
    }
    refresh();
}

void Window::play()
{
    const std::wstring game = folder.root + L"\\Dorgenark.exe";
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(hwnd, L"open", game.c_str(), nullptr, folder.root.c_str(), SW_SHOWNORMAL)) > 32)
        DestroyWindow(hwnd);
}

void Window::makeShortcut()
{
    PWSTR desktop = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desktop)))
        return;
    const std::wstring link = std::wstring(desktop) + L"\\Rogue Galaxy.lnk", game = folder.root + L"\\Dorgenark.exe";
    CoTaskMemFree(desktop);
    IShellLinkW *shell = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shell))))
        return;
    shell->SetPath(game.c_str());
    shell->SetWorkingDirectory(folder.root.c_str());
    shell->SetIconLocation(game.c_str(), 0);
    IPersistFile *file = nullptr;
    if (SUCCEEDED(shell->QueryInterface(IID_PPV_ARGS(&file))))
    {
        file->Save(link.c_str(), TRUE);
        file->Release();
    }
    shell->Release();
}

void Window::openLog()
{
    // The update's log ends where the build begins, which has its own.
    const std::wstring install = folder.root + L"\\install.log", update = folder.root + L"\\update.log";
    WIN32_FILE_ATTRIBUTE_DATA a{}, b{};
    const bool hasInstall = GetFileAttributesExW(install.c_str(), GetFileExInfoStandard, &a), hasUpdate = GetFileAttributesExW(update.c_str(), GetFileExInfoStandard, &b);
    if (!hasInstall && !hasUpdate)
    {
        MessageBeep(MB_ICONWARNING);
        return;
    }
    const std::wstring &log = hasInstall && (!hasUpdate || CompareFileTime(&a.ftLastWriteTime, &b.ftLastWriteTime) >= 0) ? install : update;
    ShellExecuteW(hwnd, L"open", L"notepad.exe", quoted(log).c_str(), nullptr, SW_SHOW);
}

void Window::close()
{
    if (working())
    {
        asksToStop = true;
        refresh();
        return;
    }
    DestroyWindow(hwnd);
}

void Window::turnTo(int to)
{
    if (working())
        return;
    page = static_cast<Page>(to % kPages);
    failed = done = Job::None;
    m_scroll = m_rowShown = 0.0f;
    m_row = m_choice = 0;
    m_hoverPage = m_hoverSpot = m_hoverRow = m_hoverChoice = -1;
    refresh();
}

void Window::press()
{
    for (const Spot &spot : m_spots)
        if (spot.row == m_row && spot.choice == m_choice && spot.press && spot.at.X > kPanelX)
        {
            const auto what = spot.press; // the page may change under it
            what();
            refresh();
            return;
        }
}

void Window::key(WPARAM key)
{
    m_mouse = false;
    m_hoverPage = m_hoverSpot = m_hoverRow = m_hoverChoice = -1;
    const int count = m_rows > 0 ? m_choices[static_cast<size_t>(m_row)] : 0;
    // One row and a text under it: up and down read the text.
    const bool reads = m_rows == 1 && m_scrollMost > 0.0f;
    switch (key)
    {
    case VK_DOWN:
    case VK_UP:
    case 'S':
    case 'W':
    {
        const int by = key == VK_DOWN || key == 'S' ? 1 : -1;
        if (reads)
            m_scroll = std::clamp(m_scroll + 26.0f * static_cast<float>(by), 0.0f, m_scrollMost);
        else if (m_rows > 0)
        {
            m_row = (m_row + by + m_rows) % m_rows;
            m_choice = 0;
        }
        break;
    }
    case VK_LEFT:
    case VK_RIGHT:
    case 'A':
    case 'D':
        m_choice = std::clamp(m_choice + (key == VK_RIGHT || key == 'D' ? 1 : -1), 0, std::max(count - 1, 0));
        break;
    case VK_PRIOR:
    case 'Q':
        turnTo(static_cast<int>(page) + kPages - 1);
        break;
    case VK_NEXT:
    case VK_TAB:
    case 'E':
        turnTo(static_cast<int>(page) + 1);
        break;
    case VK_RETURN:
    case VK_SPACE:
        press();
        return;
    case VK_ESCAPE:
        if (asksToStop)
            asksToStop = false;
        else
            close();
        break;
    default:
        return;
    }
    if (hwnd)
        refresh();
}

// A controller, where Windows has one: the D-pad moves, A chooses, B closes, LB and RB turn the page.
void Window::pad()
{
    using Get = DWORD(WINAPI *)(DWORD, XINPUT_STATE *);
    static const Get get = [] {
        HMODULE library = LoadLibraryExW(L"xinput1_4.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        return library ? reinterpret_cast<Get>(reinterpret_cast<void *>(GetProcAddress(library, "XInputGetState"))) : nullptr;
    }();
    XINPUT_STATE state{};
    if (!get || GetForegroundWindow() != hwnd || get(0, &state) != ERROR_SUCCESS)
        return;
    const WORD pressed = static_cast<WORD>(state.Gamepad.wButtons & ~m_pad);
    m_pad = state.Gamepad.wButtons;
    if (pressed)
        m_padInHand = true;
    if (pressed & XINPUT_GAMEPAD_DPAD_DOWN)
        key(VK_DOWN);
    else if (pressed & XINPUT_GAMEPAD_DPAD_UP)
        key(VK_UP);
    else if (pressed & XINPUT_GAMEPAD_DPAD_RIGHT)
        key(VK_RIGHT);
    else if (pressed & XINPUT_GAMEPAD_DPAD_LEFT)
        key(VK_LEFT);
    else if (pressed & XINPUT_GAMEPAD_A)
        key(VK_RETURN);
    else if (pressed & XINPUT_GAMEPAD_B)
        key(VK_ESCAPE);
    else if (pressed & XINPUT_GAMEPAD_RIGHT_SHOULDER)
        turnTo(static_cast<int>(page) + 1);
    else if (pressed & XINPUT_GAMEPAD_LEFT_SHOULDER)
        turnTo(static_cast<int>(page) + kPages - 1);
}

LRESULT Window::message(UINT id, WPARAM w, LPARAM l)
{
    const auto over = [&](LPARAM at) {
        const float x = static_cast<float>(GET_X_LPARAM(at)) / (scale * kShape), y = static_cast<float>(GET_Y_LPARAM(at)) / scale;
        for (int i = static_cast<int>(m_spots.size()) - 1; i >= 0; --i)
            if (m_spots[static_cast<size_t>(i)].at.Contains(x, y))
                return i;
        return -1;
    };
    switch (id)
    {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    {
        PAINTSTRUCT paintInfo;
        HDC dc = BeginPaint(hwnd, &paintInfo);
        RECT r;
        GetClientRect(hwnd, &r);
        HDC memory = CreateCompatibleDC(dc);
        HBITMAP bitmap = CreateCompatibleBitmap(dc, r.right, r.bottom);
        HGDIOBJ old = SelectObject(memory, bitmap);
        {
            Graphics g(memory);
            paint(g);
        }
        BitBlt(dc, 0, 0, r.right, r.bottom, memory, 0, 0, SRCCOPY);
        SelectObject(memory, old);
        DeleteObject(bitmap);
        DeleteDC(memory);
        EndPaint(hwnd, &paintInfo);
        return 0;
    }
    case WM_MOUSEMOVE:
    {
        TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, hwnd, 0};
        TrackMouseEvent(&track);
        const POINT where{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        if (where.x == m_last.x && where.y == m_last.y) // Windows sends these unasked
            return 0;
        m_last = where;
        const int now = over(l);
        const Spot *spot = now >= 0 ? &m_spots[static_cast<size_t>(now)] : nullptr;
        const int page = spot && spot->row < 0 && spot->at.X < kPanelX && spot->at.Y > 60.0f ? spot->choice : -1;
        if (now != m_hoverSpot || page != m_hoverPage || !m_mouse)
        {
            m_hoverSpot = now;
            m_hoverPage = page;
            m_mouse = true;
            m_hoverRow = spot ? spot->row : -1;
            m_hoverChoice = spot && spot->button ? spot->choice : -1;
            // The mouse chooses the row it is on, as in the launcher; a click does what it says.
            if (m_hoverRow >= 0)
            {
                if (spot->button)
                    m_choice = spot->choice;
                else if (m_hoverRow != m_row)
                    m_choice = 0;
                m_row = m_hoverRow;
            }
            refresh();
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        m_hoverPage = m_hoverSpot = m_hoverRow = m_hoverChoice = -1;
        m_last = {-1, -1};
        refresh();
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT)
        {
            SetCursor(m_hand ? m_hand : LoadCursorW(nullptr, IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_LBUTTONDOWN:
        if (over(l) < 0) // anywhere else moves the window
        {
            ReleaseCapture();
            SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        }
        return 0;
    case WM_LBUTTONUP:
        if (const int at = over(l); at >= 0)
        {
            const Spot spot = m_spots[static_cast<size_t>(at)]; // the page may change under it
            m_mouse = true;
            m_padInHand = false;
            if (spot.row >= 0)
            {
                m_row = spot.row;
                if (spot.button)
                    m_choice = spot.choice;
            }
            if (spot.press)
                spot.press();
            refresh();
        }
        return 0;
    case WM_MOUSEWHEEL:
        m_scroll = std::clamp(m_scroll - static_cast<float>(GET_WHEEL_DELTA_WPARAM(w)) * 0.4f, 0.0f, m_scrollMost);
        refresh();
        return 0;
    case WM_KEYDOWN:
        m_padInHand = false;
        key(w);
        return 0;
    case WM_DROPFILES:
    {
        wchar_t path[2048];
        if (DragQueryFileW(reinterpret_cast<HDROP>(w), 0, path, 2048) && !working() && !folder.disc)
            takeIso(path);
        DragFinish(reinterpret_cast<HDROP>(w));
        return 0;
    }
    case WM_TIMER:
        if (w == 1)
            pad();
        else if (w == 2 || w == 4)
            refresh();
        else if (w == 3 && waitsForGame && !gameRuns(folder.root))
            begin(folder.installed ? Job::Update : Job::Install);
        return 0;
    case kOutput:
        if (const auto lines = m_worker.take(); !lines.empty())
        {
            for (const std::string &line : lines)
            {
                progress.line(line);
                if (line.rfind("!! ", 0) != 0 && line.find('#') == std::string::npos)
                    lastLine = line.substr(0, 200);
            }
            refresh();
        }
        return 0;
    case kEnded:
        for (const std::string &line : m_worker.take())
            progress.line(line);
        ended(static_cast<DWORD>(w));
        return 0;
    case kLook:
    {
        const std::unique_ptr<Sheets> found(reinterpret_cast<Sheets *>(l));
        m_reading = false;
        if (!found->empty())
        {
            m_lookRead = true;
            sheets = std::move(*found);
            m_back.reset();
            makeHand();
            refresh();
        }
        return 0;
    }
    case kReleases:
    {
        const std::unique_ptr<std::string> body(reinterpret_cast<std::string *>(l));
        Release found;
        if (body->empty() || !rg::setup::Json(*body).newest(found))
            check = Check::Failed;
        else
        {
            release = found;
            check = folder.unfinished || rg::setup::isNewer(found.tag, folder.version) ? Check::Newer : Check::Same;
            if (std::exchange(updateAtOnce, false) && check == Check::Newer && folder.installed)
                begin(Job::Update);
        }
        refresh();
        return 0;
    }
    case WM_CLOSE:
        close();
        return 0;
    case WM_QUERYENDSESSION:
        return TRUE;
    case WM_DPICHANGED: // another screen: keep the size, drawn as it is
        return 0;
    case WM_DESTROY:
        m_worker.stop();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, id, w, l);
}

LRESULT CALLBACK procedure(HWND hwnd, UINT message, WPARAM w, LPARAM l)
{
    if (message == WM_NCCREATE)
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW *>(l)->lpCreateParams));
    auto *window = reinterpret_cast<Window *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!window || !window->hwnd)
        return DefWindowProcW(hwnd, message, w, l);
    return window->message(message, w, l);
}

void Window::create(HINSTANCE instance)
{
    WNDCLASSEXW kind{};
    kind.cbSize = sizeof kind;
    kind.lpfnWndProc = &procedure;
    kind.hInstance = instance;
    kind.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    kind.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    kind.lpszClassName = kClass;
    kind.style = CS_DROPSHADOW;
    RegisterClassExW(&kind);
    POINT mouse;
    GetCursorPos(&mouse);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof monitor;
    GetMonitorInfoW(MonitorFromPoint(mouse, MONITOR_DEFAULTTOPRIMARY), &monitor);
    const RECT &work = monitor.rcWork;
    const float room = std::min(static_cast<float>(work.right - work.left) / (kWide * kShape), static_cast<float>(work.bottom - work.top) / kHigh);
    scale = std::min(static_cast<float>(GetDpiForSystem()) / 96.0f * 648.0f / kHigh, room * 0.96f);
    const int width = static_cast<int>(std::lround(kWide * kShape * scale)), height = static_cast<int>(std::lround(kHigh * scale));
    const bool away = !variable(L"RG_SETUP_AWAY").empty();
    hwnd = CreateWindowExW((away ? WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE : WS_EX_APPWINDOW) | WS_EX_ACCEPTFILES, kClass, kTitle, WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX,
                           away ? -20000 : (work.left + work.right - width) / 2, (work.top + work.bottom - height) / 2, width, height, nullptr, nullptr, instance, this);
    const DWORD corners = 2; // rounded, on Windows 11
    if (HMODULE library = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32))
        if (const auto set = reinterpret_cast<HRESULT(WINAPI *)(HWND, DWORD, LPCVOID, DWORD)>(reinterpret_cast<void *>(GetProcAddress(library, "DwmSetWindowAttribute"))))
            set(hwnd, 33, &corners, sizeof corners);
    makeHand();
    readLook(false);
}

// A page as a picture, for tests.
int shot(Window &window, const std::wstring &file)
{
    const std::wstring page = variable(L"RG_SETUP_PAGE"), state = variable(L"RG_SETUP_STATE");
    window.page = page.empty() ? Page::Game : static_cast<Page>(std::clamp(_wtoi(page.c_str()), 0, kPages - 1));
    const std::wstring releases = variable(L"RG_SETUP_RELEASES");
    window.check = releases.empty() ? Window::Check::Same : Window::Check::Failed;
    if (!releases.empty() && rg::setup::Json(readFile(releases)).newest(window.release))
        window.check = rg::setup::isNewer(window.release.tag, window.folder.version) ? Window::Check::Newer : Window::Check::Same;
    const Job jobs[] = {Job::Install, Job::Update};
    const Job job = jobs[window.folder.installed ? 1 : 0];
    if (state == L"work" || state == L"ask")
    {
        window.job = job;
        window.asksToStop = state == L"ask";
        window.progress.line("== build the game");
        window.progress.line("[1234/2900] Building CXX object");
        window.lastLine = "[1234/2900] Building CXX object src/CMakeFiles/roguegalaxy.dir/generated/part_0123.cpp.obj";
        window.started = GetTickCount64() - 11u * 60000u;
    }
    else if (state == L"failed")
    {
        window.failed = job;
        window.progress.line("!! Downloading CMake 3.31.12 failed (curl code 6). Check the internet connection and run Install.bat again.");
        window.progress.line("C:/RogueGalaxyBuild/426187f1/src/a_folder_with_a_long_name/achievements_of_the_player.cpp:1000:14: error: no such thing");
    }
    else if (state == L"done")
        window.done = job;
    else if (state == L"wait")
        window.waitsForGame = true;
    else if (!state.empty())
        window.takeIso(state);
    window.choose(_wtoi(variable(L"RG_SETUP_ROW").c_str()));
    window.readLook(true);
    if (const int high = _wtoi(variable(L"RG_SETUP_HIGH").c_str()); high > 0)
        window.scale = static_cast<float>(high) / kHigh;
    Bitmap bitmap(static_cast<INT>(std::lround(kWide * kShape * window.scale)), static_cast<INT>(std::lround(kHigh * window.scale)), PixelFormat32bppARGB);
    Graphics g(&bitmap);
    window.paint(g);
    const CLSID png = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
    return bitmap.Save(file.c_str(), &png, nullptr) == Ok ? 0 : 1;
}

} // namespace

int WINAPI WinMain(HINSTANCE instance, HINSTANCE, LPSTR, int show)
{
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    GdiplusStartupInput input;
    ULONG_PTR token = 0;
    GdiplusStartup(&token, &input, nullptr);
    int code = 0;
    {
        Window window;
        window.folder.root = variable(L"RG_SETUP_ROOT");
        if (window.folder.root.empty())
        {
            wchar_t path[2048];
            GetModuleFileNameW(nullptr, path, 2048);
            window.folder.root = path;
            window.folder.root.resize(window.folder.root.find_last_of(L'\\'));
        }
        window.folder.look();
        const std::wstring picture = variable(L"RG_SETUP_SHOT");
        if (!picture.empty())
            code = shot(window, picture);
        else if (HWND other = FindWindowW(kClass, nullptr); other && variable(L"RG_SETUP_AWAY").empty())
        {
            ShowWindow(other, SW_RESTORE);
            SetForegroundWindow(other);
        }
        else
        {
            int count = 0;
            LPWSTR *arguments = CommandLineToArgvW(GetCommandLineW(), &count);
            for (int i = 1; i < count; ++i)
            {
                if (_wcsicmp(arguments[i], L"--update") == 0)
                {
                    window.page = Page::Update;
                    window.updateAtOnce = true;
                }
                else if (std::wstring(arguments[i]).size() > 4u && exists(arguments[i]))
                    window.takeIso(arguments[i]);
            }
            LocalFree(arguments);
            window.create(instance);
            {
                // Its picture is ready before it shows, not black for a moment.
                Bitmap once(8, 8, PixelFormat32bppPARGB);
                Graphics g(&once);
                window.paint(g);
            }
            if (variable(L"RG_SETUP_AWAY").empty())
            {
                ShowWindow(window.hwnd, show);
                SetForegroundWindow(window.hwnd);
            }
            else
                ShowWindow(window.hwnd, SW_SHOWNOACTIVATE);
            window.mouseLies();
            SetTimer(window.hwnd, 1, 50, nullptr);
            SetTimer(window.hwnd, 3, 1000, nullptr);
            window.askForReleases();
            MSG message;
            while (GetMessageW(&message, nullptr, 0, 0) > 0)
            {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            code = static_cast<int>(message.wParam);
        }
    }
    GdiplusShutdown(token);
    CoUninitialize();
    return code;
}
