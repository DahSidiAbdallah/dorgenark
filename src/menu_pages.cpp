#include "menu_pages.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>

#include "menu_page_base.h"

namespace rg::menupages
{
namespace
{

constexpr uint32_t kPad = 0x004B2570u, kPadButtons = 4u, kPadLock = 0x24Cu;
// The main menu's "Revelation's data is on its way", which would ask for it over ours.
constexpr uint32_t kRevelationWaits = 0x004823ECu;

std::mutex g_mutex;
std::shared_ptr<const GamePage> g_shown;
bool g_goes = false; // the page shown is sliding away, gone at g_goneAt
std::chrono::steady_clock::time_point g_goneAt;
std::unique_ptr<Page> g_pages[2];
int g_open = -1, g_wanted = -1, g_came = -1;
int g_closing = -1; // whose page is on its way out
Exit g_exit = Exit::None;
bool g_letGo = false; // the button that closed a page is still down: not the menu's
uint32_t g_before = 0u, g_heldMask = 0u;
std::chrono::steady_clock::time_point g_again;
std::string g_note;
std::vector<Hint> g_hints;
// The mouse, from the overlay's thread.
std::atomic<uint32_t> g_pointMoves{0u};
std::atomic<int> g_pointPart{0}, g_pointIndex{-1};

bool g_started = false;
std::chrono::steady_clock::time_point g_startAt;
constexpr auto kMenuLeaves = std::chrono::milliseconds(300);
constexpr auto kSlideAway = std::chrono::milliseconds(280);

void publish(std::shared_ptr<const GamePage> page)
{
    const std::lock_guard<std::mutex> lock(g_mutex);
    g_goes = page && page->closing;
    if (g_goes)
        g_goneAt = std::chrono::steady_clock::now() + kSlideAway;
    g_shown = std::move(page);
}

// The buttons down the column beside the rail, each over its word, as the Items screen's are.
void layHints(const std::vector<Page::Key> &keys)
{
    constexpr int kX = 54, kTop = 82, kWord = 22, kAt = 18, kNext = 36;
    g_hints.clear();
    int y = kTop;
    for (const Page::Key &key : keys)
    {
        g_hints.push_back({kX, y, key.button});
        y += kWord;
        g_hints.push_back({kX, y, key.word});
        if (!key.at.empty())
        {
            y += kAt;
            g_hints.push_back({kX, y, key.at});
        }
        y += kNext;
    }
}

Buttons buttons(const Game &game)
{
    const uint32_t now = game.word(kPad + kPadLock) == 0u ? game.word(kPad + kPadButtons) : 0u;
    const uint32_t fresh = now & ~g_before;
    g_before = now;
    uint32_t down = fresh;
    constexpr uint32_t kWays = 0x1000u | 0x4000u;
    const auto time = std::chrono::steady_clock::now();
    if (fresh & kWays)
    {
        g_heldMask = fresh & kWays;
        g_again = time + std::chrono::milliseconds(380);
    }
    else if ((now & g_heldMask) != g_heldMask)
        g_heldMask = 0u;
    else if (g_heldMask && time >= g_again)
    {
        down |= g_heldMask;
        g_again = time + std::chrono::milliseconds(90);
    }
    Buttons out;
    out.up = down & 0x1000u;
    out.down = down & 0x4000u;
    out.circle = down & 0x20u;
    out.cross = down & 0x40u;
    out.triangle = down & 0x10u;
    out.square = down & 0x80u;
    out.l1 = down & 0x4u;
    out.r1 = down & 0x8u;
    out.l2 = down & 0x1u;
    out.r2 = down & 0x2u;
    static uint32_t seen = 0u;
    if (const uint32_t moves = g_pointMoves.load(std::memory_order_acquire); moves != seen)
    {
        seen = moves;
        out.moved = true;
        out.part = static_cast<dq8::ui::GamePagePart>(g_pointPart.load(std::memory_order_relaxed));
        out.index = g_pointIndex.load(std::memory_order_relaxed);
    }
    return out;
}

} // namespace

void Page::turn(const Game &game, int tab)
{
    const int tabs = std::max(1, static_cast<int>(m_view.tabs.size()));
    m_view.tab = (tab % tabs + tabs) % tabs;
    m_view.row = 0;
    renew(game);
}

void Page::renew(const Game &game)
{
    m_view.rows.clear();
    m_view.empty.clear();
    list(game);
    m_view.row = std::clamp(m_view.row, 0, std::max(0, static_cast<int>(m_view.rows.size()) - 1));
    m_view.heading.clear();
    m_view.parts.clear();
    m_view.lines.clear();
    m_keys.clear();
    beside(game);
}

void Page::step(const Game &game, const Buttons &pressed)
{
    using dq8::ui::GamePagePart;
    if (!m_view.said.empty() && std::chrono::steady_clock::now() > m_saidUntil)
        m_view.said.clear();
    if (pressed.moved)
    {
        m_mouse = true;
        m_part = pressed.part;
        m_partIndex = pressed.index;
    }
    else if (pressed.up || pressed.down || pressed.l1 || pressed.r1)
        m_mouse = false;
    const bool asking = !m_view.ask.empty();
    // A click on nothing that can be chosen does nothing.
    const bool cross = pressed.cross && (!m_mouse || m_part == (asking ? GamePagePart::Answer : GamePagePart::Row));
    if (asking)
    {
        const int count = static_cast<int>(m_view.answers.size()), by = int(pressed.down) - int(pressed.up);
        int to = m_view.answer;
        if (by != 0 && count > 1)
            to = (m_view.answer + by + count) % count;
        else if (pressed.moved && m_part == GamePagePart::Answer && m_partIndex < count)
            to = m_partIndex;
        if (to != m_view.answer)
        {
            m_view.answer = to;
            game.sound(kSoundMove);
        }
        if (pressed.circle || cross)
        {
            game.sound(cross ? kSoundYes : kSoundNo);
            m_view.ask.clear();
            m_part = GamePagePart::None;
            if (cross && count > 0)
            {
                const int answer = m_answers[static_cast<size_t>(m_view.answer)];
                answered(game, answer);
                if (!m_done && m_view.ask.empty())
                    renew(game);
            }
        }
        return;
    }
    if (pressed.circle)
    {
        game.sound(kSoundNo);
        if (!back(game))
            m_done = true;
        return;
    }
    const int tabs = static_cast<int>(m_view.tabs.size());
    int tab = m_view.tab + int(pressed.r1) - int(pressed.l1);
    if (pressed.cross && m_mouse && m_part == GamePagePart::Tab && m_partIndex < tabs)
        tab = m_partIndex;
    if (tab != m_view.tab && tabs > 1)
    {
        game.sound(kSoundMove);
        turned();
        turn(game, tab);
        return;
    }
    const int count = static_cast<int>(m_view.rows.size());
    int row = m_view.row;
    if (const int by = int(pressed.down) - int(pressed.up); by != 0 && count > 1)
        row = (m_view.row + by + count) % count;
    else if (pressed.moved && m_part == GamePagePart::Row && m_partIndex < count)
        row = m_partIndex;
    if (row != m_view.row)
    {
        game.sound(kSoundMove);
        m_view.row = row;
        renew(game);
        return;
    }
    Buttons left = pressed;
    left.cross = cross;
    if (left.cross || left.square || left.triangle || left.l2 || left.r2)
        press(game, left);
    else if (changed(game))
        renew(game);
}

bool unlocked(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, int which)
{
    const Game game{rdram, ctx, runtime};
    const uint32_t party = game.party();
    if (!party)
        return false;
    if (which == 0)
        return !game.gear(kCastTrap).empty();
    static const bool log = std::getenv("RG_MENU_PAGES_LOG") != nullptr;
    bool has = false;
    for (const uint32_t stack : game.stacks())
    {
        const uint32_t def = game.word(stack + 0x10u);
        const std::string name = game.name(def);
        if (log && (game.get<int8_t>(def + 2u) > 9 || name == "Toady"))
            std::fprintf(stderr, "[pages] item %04X kind %d icon %d %s\n", game.id(def), game.get<int8_t>(def + 2u), game.icon(def), name.c_str());
        has = has || name == "Toady";
    }
    return has;
}

void show(int which) { g_wanted = which; }
bool open() { return g_open >= 0 || g_wanted >= 0 || g_closing >= 0 || g_letGo; }
int shown() { return g_open >= 0 ? g_open : g_closing; }
bool closing() { return g_closing >= 0; }
const std::vector<Hint> &hints() { return g_hints; }
void pointed(dq8::ui::GamePagePart part, int index)
{
    g_pointPart.store(static_cast<int>(part), std::memory_order_relaxed);
    g_pointIndex.store(index, std::memory_order_relaxed);
    g_pointMoves.fetch_add(1u, std::memory_order_release);
}
bool news(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, int which)
{
    const Game game{rdram, ctx, runtime};
    return which == 0 ? insectronNews(game) : toadyNews(game);
}
int returning(int extra)
{
    const int came = g_came;
    g_came = -1;
    return came >= 0 ? came : (void(extra), -1);
}
Exit takeExit() { return std::exchange(g_exit, Exit::None); }

void frame(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!open())
        return;
    R5900Context look = *ctx;
    const Game game{rdram, &look, runtime};
    if (g_open < 0 && g_wanted < 0)
    {
        if (g_closing >= 0 && page() == nullptr)
        {
            // Revelation's data again, as the main menu keeps it.
            g_closing = -1;
            game.loaded(1);
            game.put<uint8_t>(kRevelationWaits, 1u);
        }
        g_letGo = (game.word(kPad + kPadButtons) & 0xF0u) != 0u;
        return;
    }
    if (g_wanted >= 0)
    {
        g_open = g_wanted;
        g_wanted = -1;
        g_before = 0xFFFFFFFFu; // what opened it is still down
        g_heldMask = 0u;
        game.put<uint8_t>(kRevelationWaits, 0u);
        g_started = false;
        g_startAt = std::chrono::steady_clock::now() + kMenuLeaves;
    }
    if (!g_started)
    {
        // The menu's rows slide off first, as they do for the game's own: what the page has to
        // ask the game for would hold that up.
        if (std::chrono::steady_clock::now() < g_startAt)
            return;
        g_started = true;
        auto &page = g_pages[g_open];
        if (!page)
            page = g_open == 0 ? makeInsectronPage() : makeToadyPage();
        page->start(game);
    }
    Page &page = *g_pages[g_open];
    page.step(game, buttons(game));
    if (page.done())
    {
        const int which = std::exchange(g_open, -1);
        g_hints.clear();
        GamePage last = page.view();
        last.ask.clear();
        if (g_exit == Exit::Items)
        {
            last.covering = true;
            last.said = g_note;
            last.saidTone = Tone::Gold;
        }
        else
            last.closing = true;
        publish(std::make_shared<const GamePage>(std::move(last)));
        if (g_exit == Exit::None)
        {
            g_closing = g_came = which;
            g_letGo = true;
        }
        return;
    }
    layHints(page.keys());
    publish(std::make_shared<const GamePage>(page.view()));
}

std::shared_ptr<const GamePage> page()
{
    const std::lock_guard<std::mutex> lock(g_mutex);
    if (g_goes && std::chrono::steady_clock::now() >= g_goneAt)
        g_shown.reset();
    return g_shown;
}

void leaveFor(Exit where, const char *note)
{
    g_exit = where;
    g_came = where == Exit::Items ? 1 : 0; // the row to be back on
    g_note = note;
}
void endNote()
{
    if (g_open < 0)
        publish(nullptr);
}

} // namespace rg::menupages
