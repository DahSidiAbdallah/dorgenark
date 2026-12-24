#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "game_call.h"
#include "menu_pages.h"
#include "ps2_runtime.h"
#include "ui/ui_game_page.h"

// What the main menu's pages share (menu_pages.cpp; insectron_page.cpp, toady_page.cpp).
namespace rg::menupages
{

using dq8::ui::GamePage;
using dq8::ui::GamePageItem;
using dq8::ui::GamePageLine;
using dq8::ui::Tone;

struct Game
{
    uint8_t *rdram;
    const R5900Context *ctx;
    PS2Runtime *runtime;

    template <class T> T get(uint32_t at) const
    {
        T value{};
        at &= 0x1FFFFFFFu;
        if (at && at + sizeof(T) <= PS2_RAM_SIZE)
            std::memcpy(&value, rdram + at, sizeof(T));
        return value;
    }
    template <class T> void put(uint32_t at, T value) const
    {
        at &= 0x1FFFFFFFu;
        if (at && at + sizeof(T) <= PS2_RAM_SIZE)
            std::memcpy(rdram + at, &value, sizeof(T));
    }
    uint32_t word(uint32_t at) const { return get<uint32_t>(at); }
    uint32_t call(uint32_t function, std::initializer_list<uint32_t> arguments) const
    {
        return callGame(rdram, ctx, runtime, function, arguments);
    }
    // A virtual of an object's.
    uint32_t ask(uint32_t object, uint32_t slot, std::initializer_list<uint32_t> more = {}) const
    {
        const uint32_t table = word(object), function = table ? word(table + slot) : 0u;
        if (!function)
            return 0u;
        return more.size() ? callGame(rdram, ctx, runtime, function, {object, *more.begin()})
                           : callGame(rdram, ctx, runtime, function, {object});
    }
    std::string text(uint32_t at, size_t most = 48u) const
    {
        at &= 0x1FFFFFFFu;
        if (!at || at + most >= PS2_RAM_SIZE)
            return std::string();
        const char *from = reinterpret_cast<const char *>(rdram + at);
        return std::string(from, strnlen(from, most));
    }
    uint32_t data() const { return 0x004B8B30u; } // GetGameData
    uint32_t party() const { return word(data() + 0x18u); }
    // An item's definition: its name +0xC, its picture +0x2C.
    uint32_t definition(uint16_t id) const
    {
        const uint32_t table = word(word(word(data() + 8u) + 0x40u) + 8u);
        const uint32_t method = table ? word(word(table) + 0x70u) : 0u;
        return method && id ? call(method, {table, id}) & 0x1FFFFFFFu : 0u;
    }
    // A description: in the game's memory its line breaks are a \ and an n.
    std::string about(uint32_t def) const
    {
        std::string out = def ? text(word(def + 0x30u), 220u) : std::string();
        for (size_t at; (at = out.find("\\n")) != std::string::npos;)
            out.replace(at, 2u, " ");
        std::replace(out.begin(), out.end(), '\n', ' ');
        return out;
    }
    std::string name(uint32_t def) const { return def ? text(word(def + 0xCu)) : std::string(); }
    int icon(uint32_t def) const { return def ? get<int16_t>(def + 0x2Cu) : -1; }
    uint16_t id(uint32_t def) const { return def ? get<uint16_t>(def) : 0u; }
    // Every stack the party has, in the bag or put away.
    std::vector<uint32_t> stacks() const
    {
        std::vector<uint32_t> out;
        const uint32_t pool = word(party() + 0x168u);
        const uint32_t elements = word(pool + 8u), stride = word(pool + 0x10u), size = word(pool + 0x14u), used = word(pool + 0x20u);
        for (uint32_t i = 0u; pool && i < size && i < 4096u; ++i)
            if (word(used + (i >> 5u) * 4u) & (1u << (i & 31u)))
                out.push_back(elements + stride * i);
        return out;
    }
    // The traps (cast 0x3D3CD0) or the cages (0x3D3C80) among them, the simplest first.
    std::vector<uint32_t> gear(uint32_t cast) const
    {
        std::vector<uint32_t> out;
        for (const uint32_t stack : stacks())
            if (const uint32_t object = call(cast, {stack}); object && word(object + 0x18u))
                out.push_back(object);
        std::stable_sort(out.begin(), out.end(), [this](uint32_t a, uint32_t b) { return id(word(a + 0x10u)) < id(word(b + 0x10u)); });
        return out;
    }
    // Whether a stack lies on one of the bag's pages.
    bool inBag(uint32_t stack) const
    {
        const int place = get<int16_t>(stack + 6u);
        return place >= static_cast<int32_t>(word(0x00465A08u)) && place <= static_cast<int32_t>(word(0x00465A10u));
    }
    // A stack out of the storage to the bag's first free place: where a stack is is its place
    // alone (revelation_storage_logic.h's setPlace). False with the bag full.
    bool toBag(uint32_t stack) const
    {
        if (inBag(stack))
            return true;
        const int first = static_cast<int32_t>(word(0x00465A08u)), last = static_cast<int32_t>(word(0x00465A10u));
        std::vector<bool> taken(static_cast<size_t>(std::max(0, last - first + 1)), false);
        for (const uint32_t other : stacks())
            if (const int place = get<int16_t>(other + 6u); place >= first && place <= last)
                taken[static_cast<size_t>(place - first)] = true;
        const auto room = std::find(taken.begin(), taken.end(), false);
        if (room == taken.end())
            return false;
        put<int16_t>(stack + 6u, static_cast<int16_t>(first + (room - taken.begin())));
        return true;
    }
    void sound(uint32_t id) const { call(0x00289EF0u, {id}); }
    // The world data's part `kind` (1 Revelation's, 3 the fusions, 4 where Insectors live, 5 the
    // Insectors' care): asked for, and whether it is there.
    bool loaded(int kind) const
    {
        const uint32_t manager = 0x004B8A80u, request = word(manager + 0x28u);
        if (!request || !(call(0x003EEF10u, {manager}) & 0xFFu))
            return false;
        if (get<int16_t>(request) == kind)
            return true;
        call(0x003F08F0u, {manager});
        call(0x003F0960u, {manager, static_cast<uint32_t>(kind)});
        return false;
    }
};

constexpr uint32_t kCastTrap = 0x003D3CD0u, kCastCage = 0x003D3C80u;
constexpr uint32_t kSoundMove = 4u, kSoundYes = 5u, kSoundNo = 6u;

struct Buttons
{
    bool up = false, down = false, cross = false, circle = false, square = false, triangle = false;
    bool l1 = false, r1 = false, l2 = false, r2 = false;
    // The mouse, when it has moved since the last time: what it is on.
    bool moved = false;
    dq8::ui::GamePagePart part = dq8::ui::GamePagePart::None;
    int index = -1;
};

class Page
{
public:
    virtual ~Page() = default;
    void start(const Game &game)
    {
        m_done = false;
        m_view = GamePage();
        m_saidUntil = {};
        begin(game);
        turn(game, 0);
    }
    void step(const Game &game, const Buttons &pressed);
    bool done() const { return m_done; }
    const GamePage &view() const { return m_view; }
    // Each button with what it does: a word, and for what it turns through, what that is at.
    struct Key
    {
        const char *button;
        std::string word, at = {};
    };
    const std::vector<Key> &keys() const { return m_keys; }

protected:
    virtual void begin(const Game &game) = 0;
    // The tab's rows (m_view.rows, empty), then what is beside the chosen one.
    virtual void list(const Game &game) = 0;
    virtual void beside(const Game &game) = 0;
    virtual void press(const Game &game, const Buttons &pressed) = 0;
    virtual void answered(const Game &, int) {}
    // Circle: true when the page only steps back within itself.
    virtual bool back(const Game &) { return false; }
    virtual void turned() {} // to another tab
    // Each frame: whether something the page shows has changed by itself.
    virtual bool changed(const Game &) { return false; }

    void turn(const Game &game, int tab);
    void renew(const Game &game); // the same tab again, the cursor kept where it can be
    // `at` the answer the cursor starts on.
    void ask(std::string question, std::vector<std::pair<std::string, int>> answers, int at = 0)
    {
        m_view.ask = std::move(question);
        m_view.answers.clear();
        m_answers.clear();
        for (auto &[text, id] : answers)
        {
            m_view.answers.push_back(std::move(text));
            m_answers.push_back(id);
        }
        m_view.answer = std::clamp(at, 0, std::max(0, static_cast<int>(m_view.answers.size()) - 1));
    }
    void say(std::string text, Tone tone = Tone::Good)
    {
        m_view.said = std::move(text);
        m_view.saidTone = tone;
        m_saidUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(2800);
    }

    GamePage m_view;
    std::vector<Key> m_keys;
    bool m_done = false;

private:
    std::vector<int> m_answers;
    // The mouse's part since it last moved, until a button moves the cursor.
    bool m_mouse = false;
    dq8::ui::GamePagePart m_part = dq8::ui::GamePagePart::None;
    int m_partIndex = -1;
    std::chrono::steady_clock::time_point m_saidUntil{};
};

// Before a page is done: where the menu goes then.
void leaveFor(Exit where);

std::unique_ptr<Page> makeInsectronPage();
std::unique_ptr<Page> makeToadyPage();
// Something to see there, for the main menu's row.
bool insectronNews(const Game &game);
bool toadyNews(const Game &game);

} // namespace rg::menupages
