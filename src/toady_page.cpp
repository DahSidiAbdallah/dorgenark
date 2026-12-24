#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <set>

#include "alchemax_almanac.h"
#include "menu_page_base.h"
#include "toady_logic.h"

// Toady: what he can make now, what is nearly there and what it lacks, everything he knows,
// and the weapons the player keeps an eye on. What he eats, and the fusion itself, stay his:
// Cross goes to his own screen with the two weapons chosen.
namespace rg::menupages
{
namespace
{

using rg::alchemaxalmanac::PageEntry;
using rg::alchemaxalmanac::PagePart;

constexpr int kOwnerCount = 8;

class ToadyPage final : public Page
{
    enum Tab
    {
        kReadyTab,
        kAlmostTab,
        kAllTab,
        kTrackedTab,
        kGuideTab
    };
    std::vector<PageEntry> m_entries;
    std::vector<size_t> m_shown;
    std::set<uint16_t> m_tracked; // by what they become, kept beside the memory card
    bool m_trackedRead = false, m_known = false;
    std::array<std::string, kOwnerCount> m_names; // the party's, as the game has them
    std::array<uint32_t, kOwnerCount> m_charas{};
    int m_owner = -1; // whose weapons are shown; -1 everyone's
    // Each list has its own order, kept beside the memory card.
    static constexpr std::array<rg::toady::logic::Sorting, 4> kUsual = {
        {{rg::toady::logic::Sort::Gain}, {rg::toady::logic::Sort::Soonest}, {rg::toady::logic::Sort::Fighter}, {rg::toady::logic::Sort::Soonest}}};
    std::array<rg::toady::logic::Sorting, 4> m_sorts = kUsual;
    rg::toady::logic::Show m_show = rg::toady::logic::Show::All;
    bool m_sortsRead = false;
    // What each fighter wears now, first weapon and second: its attack, or -1.
    std::array<std::array<int, 2>, kOwnerCount> m_worn{};
    enum Answer : int
    {
        kNo = 0,
        kFeed,
        kFetch,
        kEveryone = 50,
        kOneFighter,
        kSortBy = 100,
        kShowOnly = 200,
        kFighter = 300
    };
    rg::toady::logic::Sorting &sorting() { return m_sorts[static_cast<size_t>(std::clamp<int>(m_view.tab, 0, kTrackedTab))]; }
    static std::filesystem::path sortsFile() { return PS2Runtime::getIoPaths().mcRoot / "toady-sorting.txt"; }
    void readSorts()
    {
        if (std::exchange(m_sortsRead, true))
            return;
        std::ifstream in(sortsFile());
        int by = 0, turned = 0;
        for (auto &one : m_sorts)
            if (in >> by >> turned && by >= 0 && by < static_cast<int>(rg::toady::logic::Sort::Count))
                one = {static_cast<rg::toady::logic::Sort>(by), turned != 0};
    }
    void keepSorts() const
    {
        std::ofstream out(sortsFile(), std::ios::trunc);
        for (const auto &one : m_sorts)
            out << static_cast<int>(one.by) << ' ' << int(one.turned) << '\n';
    }

    static std::filesystem::path trackedFile() { return PS2Runtime::getIoPaths().mcRoot / "toady-tracked.txt"; }
    void readTracked()
    {
        if (std::exchange(m_trackedRead, true))
            return;
        std::ifstream in(trackedFile());
        unsigned id = 0u;
        while (in >> std::hex >> id)
            m_tracked.insert(static_cast<uint16_t>(id));
    }
    void keepTracked() const
    {
        std::ofstream out(trackedFile(), std::ios::trunc);
        for (const uint16_t id : m_tracked)
            out << std::hex << id << '\n';
    }

    static rg::toady::logic::Fusion fusion(const PageEntry &e)
    {
        const auto part = [](const PagePart &p) { return rg::toady::logic::Part{p.owned, p.inBag, p.seasoned, p.tooRich}; };
        return {part(e.a), part(e.b), e.ready};
    }
    std::string owner(const PageEntry &e) const
    {
        return e.owner >= 0 && e.owner < kOwnerCount ? m_names[static_cast<size_t>(e.owner)] : "";
    }
    // Its attack against the better of the two it is made of.
    static int gain(const PageEntry &e) { return e.result.attack - std::max(e.a.attack, e.b.attack); }
    // One of the two again: nothing gained, the other used up (toady_logic.h).
    static bool remade(const PageEntry &e) { return rg::toady::logic::remakes(e.a.id, e.b.id, e.result.id); }
    // What it becomes stays a secret until both weapons are the player's, as in his Almanac.
    static bool named(const PageEntry &e) { return (e.a.owned && e.b.owned) || e.result.owned; }

    void begin(const Game &game) override
    {
        m_view.title = "Toady";
        m_view.picture = 1;
        m_view.tabs = {"Ready", "Almost Ready", "Almanac", "Tracked", "Guide"};
        m_known = false;
        m_charas.fill(0u);
        rg::alchemaxalmanac::pageStarts();
        readTracked();
        readSorts();
        for (auto &one : m_worn)
            one.fill(-1);
        // Whose each weapon is, from one of theirs: ItemFindOwnerChara, and its own name.
        for (const uint32_t stack : game.stacks())
        {
            const uint32_t def = game.word(stack + 0x10u);
            const int kind = game.get<int8_t>(def + 2u), n = game.get<int16_t>(def + 8u) - 0x2AF9;
            if (!def || (kind != 0 && kind != 1) || n < 0 || n >= kOwnerCount || m_charas[static_cast<size_t>(n)])
                continue;
            if (const uint32_t chara = game.call(0x003D4D80u, {stack, 0u}))
            {
                m_charas[static_cast<size_t>(n)] = chara;
                m_names[static_cast<size_t>(n)] = game.text(game.ask(chara, 0x60u), 16u);
                for (const bool second : {false, true})
                    if (const uint32_t held = inHand(game, n, second))
                        m_worn[static_cast<size_t>(n)][second] = attackOf(game, held);
            }
        }
        for (size_t n = 0; n < m_names.size(); ++n)
            if (m_names[n].empty())
                m_names[n] = "Someone new"; // not met yet
        learn(game);
    }
    // The definition of the weapon a fighter has in hand (0 none), and a weapon's attack.
    uint32_t inHand(const Game &game, int owner, bool second) const
    {
        const uint32_t chara = owner >= 0 && owner < kOwnerCount ? m_charas[static_cast<size_t>(owner)] : 0u;
        const uint32_t stack = chara ? game.ask(chara, second ? 0x38Cu : 0x388u) : 0u;
        return stack ? game.word(stack + 0x10u) : 0u;
    }
    static int attackOf(const Game &game, uint32_t def) { return game.get<uint16_t>(game.word(def + 0x20u) + 6u) & 0x3FF; }
    // Its attack against what its owner has in hand; without anything there, all of it.
    int upgrade(const PageEntry &e) const
    {
        const int worn = e.owner >= 0 && e.owner < kOwnerCount ? m_worn[static_cast<size_t>(e.owner)][e.subWeapon] : -1;
        return e.result.attack - std::max(0, worn);
    }
    rg::toady::logic::Keys keysOf(const PageEntry &e) const
    {
        return {gain(e), upgrade(e), e.result.attack, rg::toady::logic::nearness(fusion(e)), e.result.level, e.owner,
                e.result.owned, named(e), e.result.name.c_str()};
    }
    static bool stored(const PageEntry &e) { return (e.a.owned && !e.a.inBag) || (e.b.owned && !e.b.inBag); }
    void learn(const Game &game)
    {
        if (!m_known && game.loaded(3))
            m_known = rg::alchemaxalmanac::pageEntries(game.rdram, game.ctx, game.runtime, m_entries);
    }
    bool changed(const Game &game) override
    {
        if (m_known)
            return false;
        learn(game);
        return m_known;
    }

    void list(const Game &) override
    {
        using namespace rg::toady::logic;
        m_shown.clear();
        if (m_view.tab == kGuideTab)
        {
            for (const char *name : kGuideNames)
                m_view.rows.push_back({-2, false, name, "", Tone::Dim, -1.0f});
            return;
        }
        for (size_t i = 0; i < m_entries.size(); ++i)
        {
            const PageEntry &e = m_entries[i];
            if ((m_owner >= 0 && e.owner != m_owner) || !shows(m_show, e.subWeapon, e.result.owned))
                continue;
            const int near = nearness(fusion(e));
            if ((m_view.tab == kReadyTab && e.ready) || (m_view.tab == kAlmostTab && !e.ready && near >= kMissingOne) ||
                m_view.tab == kAllTab || (m_view.tab == kTrackedTab && m_tracked.count(e.result.id)))
                m_shown.push_back(i);
        }
        const Sorting by = sorting();
        std::stable_sort(m_shown.begin(), m_shown.end(), [&](size_t x, size_t y) {
            return compare(keysOf(m_entries[x]), keysOf(m_entries[y]), by) < 0;
        });
        // Ready: what only makes another of one of its two goes last, whatever the order.
        if (m_view.tab == kReadyTab)
            std::stable_partition(m_shown.begin(), m_shown.end(), [&](size_t i) { return !remade(m_entries[i]); });
        for (const size_t i : m_shown)
        {
            const PageEntry &e = m_entries[i];
            const bool known = named(e), tracked = m_tracked.count(e.result.id) != 0u;
            GamePageItem row{e.result.icon, !known, known ? e.result.name : "? ? ?", "", Tone::Dim, -1.0f};
            if (e.ready && remade(e) && known)
            {
                row.note = owner(e) + ": no gain, makes another";
                row.tone = Tone::Dim;
            }
            else if (e.ready)
            {
                const int by = gain(e);
                row.note = owner(e) + (by > 0 ? ": attack +" + std::to_string(by) : by < 0 ? ": weaker for now, " + std::to_string(by) : std::string(": as strong"));
                row.tone = by > 0 ? Tone::Good : by < 0 ? Tone::Bad : Tone::Plain;
            }
            else if (e.a.inBag && e.b.inBag)
            {
                row.meter = static_cast<float>(e.a.seasoned + e.b.seasoned) / 200.0f;
                row.note = owner(e) + (e.a.tooRich || e.b.tooRich ? ": too rich for him" : ": season them");
            }
            else if (e.a.owned && e.b.owned)
                row.note = owner(e) + ": in storage";
            else if (e.a.owned || e.b.owned)
                row.note = owner(e) + ": needs " + (e.a.owned ? e.b.name : e.a.name);
            else
                row.note = owner(e) + ": you have neither";
            // What the list is sorted on, where the note doesn't say it.
            if (known && (by.by == Sort::Attack || by.by == Sort::Level || by.by == Sort::Upgrade))
            {
                const int up = upgrade(e);
                row.meter = -1.0f;
                row.note = owner(e) + (by.by == Sort::Attack  ? ": attack " + std::to_string(e.result.attack)
                                       : by.by == Sort::Level ? ": level " + std::to_string(e.result.level)
                                       : up == 0              ? std::string(": as strong as what is worn")
                                                              : ": " + std::string(up > 0 ? "+" : "") + std::to_string(up) + " on what is worn");
                if (by.by == Sort::Upgrade)
                    row.tone = up > 0 ? Tone::Good : up < 0 ? Tone::Bad : Tone::Plain;
                else
                    row.tone = e.ready ? Tone::Good : Tone::Dim;
            }
            if (tracked && m_view.tab != kTrackedTab)
            {
                row.note += ", tracked";
                if (row.tone == Tone::Dim)
                    row.tone = Tone::Gold;
            }
            m_view.rows.push_back(std::move(row));
        }
        if (!m_known)
            m_view.empty = {{"Toady is thinking...", Tone::Dim}};
        else if (m_view.tab == kReadyTab)
            m_view.empty = {{"Nothing is ready to fuse."}, {"Almost Ready shows what is close, and what it still needs.", Tone::Dim}};
        else if (m_view.tab == kAlmostTab)
            m_view.empty = {{"You need at least one of a fusion's two weapons."}, {"The Almanac has them all.", Tone::Dim}};
        else if (m_view.tab == kTrackedTab)
            m_view.empty = {{"You track no weapon yet."}, {"Choose Track on any weapon in the other tabs, and its steps stay here.", Tone::Dim}};
        else
            m_view.empty = {{"Nothing here."}};
        if (m_known && (m_owner >= 0 || m_show != Show::All))
            m_view.empty.insert(m_view.empty.begin(), {"Showing only: " + showing() + "."});
    }

    std::string showing() const
    {
        using rg::toady::logic::Show;
        const std::string what = rg::toady::logic::kShowNames[static_cast<int>(m_show)];
        return m_owner < 0 ? what : m_names[static_cast<size_t>(m_owner)] + (m_show == Show::All ? "" : ", " + what);
    }
    const PageEntry *maker(uint16_t result) const
    {
        const auto found = std::find_if(m_entries.begin(), m_entries.end(), [&](const PageEntry &e) { return e.result.id == result; });
        return found != m_entries.end() ? &*found : nullptr;
    }
    static GamePageItem picture(const PagePart &p)
    {
        GamePageItem item{p.icon, !p.owned, p.name, "", Tone::Dim, -1.0f};
        if (!p.owned)
        {
            item.note = "needed";
            item.tone = Tone::Bad;
        }
        else if (!p.inBag)
        {
            item.note = "in storage";
            item.tone = Tone::Gold;
        }
        else
        {
            item.meter = static_cast<float>(p.seasoned) / 100.0f;
            item.note = p.tooRich ? "too rich" : p.seasoned >= 100 ? "seasoned" : std::to_string(p.seasoned) + "%";
            item.tone = p.tooRich ? Tone::Bad : p.seasoned >= 100 ? Tone::Good : Tone::Plain;
        }
        return item;
    }
    // The weapon its owner has in hand now, for something to hold the new one against.
    void worn(const Game &game, const PageEntry &e)
    {
        const uint32_t def = inHand(game, e.owner, e.subWeapon);
        if (!def)
            return;
        const int attack = attackOf(game, def), by = e.result.attack - attack;
        m_view.lines.push_back({owner(e) + " has " + game.name(def) + ", attack " + std::to_string(attack) +
                                    (by ? std::string(" (") + (by > 0 ? "+" : "") + std::to_string(by) + ")" : ""),
                                by > 0 ? Tone::Good : by < 0 ? Tone::Bad : Tone::Plain});
    }
    void beside(const Game &game) override
    {
        const size_t row = static_cast<size_t>(m_view.row);
        if (m_view.tab == kGuideTab)
        {
            m_keys = {{"(A)", "Visit"}};
            guide(row);
            return;
        }
        const PageEntry *e = row < m_shown.size() ? &m_entries[m_shown[row]] : nullptr;
        if (e && (e->ready || stored(*e)))
            m_keys.push_back({"(X)", e->ready ? "Fuse" : "Fetch"});
        if (e)
            m_keys.push_back({"(#)", m_tracked.count(e->result.id) ? "Untrack" : "Track"});
        m_keys.push_back({"(A)", "Visit"});
        m_keys.push_back({"[l2]", "Sort", rg::toady::logic::kSortNames[static_cast<int>(sorting().by)]});
        m_keys.push_back({"[r2]", "Show", showing()});
        if (e)
            about(game, *e);
    }
    void about(const Game &game, const PageEntry &e)
    {
        m_view.heading = owner(e) + (e.subWeapon ? "'s second weapon" : "'s weapon") + ", level " + std::to_string(e.result.level);
        GamePageItem result{e.result.icon, !named(e), named(e) ? e.result.name : "? ? ?", "", Tone::Good, -1.0f};
        if (named(e))
            result.note = "Attack " + std::to_string(e.result.attack);
        m_view.parts = {picture(e.a), picture(e.b), result};
        auto &lines = m_view.lines;
        if (named(e))
        {
            const int by = gain(e);
            lines.push_back({"Attack " + std::to_string(e.a.attack) + " and " + std::to_string(e.b.attack) + " become " +
                                 std::to_string(e.result.attack) + (by ? std::string(" (") + (by > 0 ? "+" : "") + std::to_string(by) + ")" : ""),
                             by > 0 ? Tone::Good : by < 0 ? Tone::Bad : Tone::Plain});
            worn(game, e);
            if (const std::string about = game.about(game.definition(e.result.id)); !about.empty())
                lines.push_back({about, Tone::Dim});
        }
        lines.push_back({""});
        if (e.ready && remade(e) && named(e))
        {
            const PagePart &lost = e.result.id == e.a.id ? e.b : e.a;
            lines.push_back({"This only makes another " + e.result.name + ". " + lost.name + " is used up for it.", Tone::Bad});
        }
        else if (e.ready)
            lines.push_back({"Both are seasoned. Toady eats them, and they are gone.", Tone::Gold});
        else
        {
            lines.push_back({"Still to do:", Tone::Dim});
            for (const PagePart *p : {&e.a, &e.b})
                step(*p, p == &e.b && e.a.id == e.b.id);
        }
        if (e.result.owned)
            lines.push_back({"You already have one.", Tone::Dim});
    }
    void step(const PagePart &p, bool second)
    {
        auto &lines = m_view.lines;
        if (!p.owned || (second && !p.inBag))
        {
            lines.push_back({(second ? "Get another " : "Get ") + p.name});
            if (const PageEntry *from = maker(p.id); from && !second)
                lines.push_back({"  Toady can make it: " + from->a.name + " + " + from->b.name, Tone::Gold});
        }
        else if (!p.inBag)
            lines.push_back({"Take " + p.name + " out of storage"});
        else if (p.seasoned < 100)
            lines.push_back({"Fight with " + p.name, Tone::Plain, static_cast<float>(p.seasoned) / 100.0f});
        else if (p.tooRich)
            lines.push_back({p.name + " is too rich for Toady. Ask his big brother.", Tone::Bad});
        else
            lines.push_back({p.name + " is ready", Tone::Good, 1.0f});
    }

    static constexpr const char *kGuideNames[] = {"Fusing weapons", "Seasoning", "Finding a weapon", "Keeping track"};
    void guide(size_t row)
    {
        static const std::vector<std::vector<GamePageLine>> kPages = {
            {{"Toady eats two weapons and gives you a new one."},
             {"Ready lists what he can make with what you carry. Choose Fuse and it is done."},
             {"Both weapons are gone afterwards, so look at what you gain first.", Tone::Gold},
             {"He only takes weapons from your bag, not from storage."}},
            {{"He wants weapons seasoned by well-use: fight with them until their bar is full."},
             {"Some weapons are too rich for him. His big brother takes those."}},
            {{"Sort puts a list in the order you like: what gains the most, beats what you wear, is ready soonest, and more."},
             {"Choose the same order again to turn it round. Each list keeps its own.", Tone::Gold},
             {"Show picks whose weapons you see, first or second weapons, or only those you don't have."}},
            {{"Choose Track on any weapon. Tracked shows each step: what to find, what to season."},
             {"When something it needs can be fused too, it says from what."},
             {"The main menu marks Toady as New once a tracked weapon is ready."},
             {"The Almanac has every weapon he can make. What you can't make yet stays ? ? ?.", Tone::Gold}}};
        if (row < kPages.size())
        {
            m_view.heading = kGuideNames[row];
            m_view.lines = kPages[row];
        }
    }

    void press(const Game &game, const Buttons &pressed) override
    {
        const size_t row = static_cast<size_t>(m_view.row);
        if (m_view.tab != kGuideTab && pressed.l2)
        {
            game.sound(kSoundYes);
            using namespace rg::toady::logic;
            std::vector<std::pair<std::string, int>> answers;
            const Sorting now = sorting();
            for (int i = 0; i < static_cast<int>(Sort::Count); ++i)
                answers.push_back({chosen(now, static_cast<Sort>(i)).turned ? kOrders[i].turned : kOrders[i].usual, kSortBy + i});
            ask("Sort by", std::move(answers), static_cast<int>(now.by));
            return;
        }
        if (m_view.tab != kGuideTab && pressed.r2)
        {
            game.sound(kSoundYes);
            ask("Show", {{"Every weapon", kEveryone}, {"One fighter's", kOneFighter}, {"First weapons", kShowOnly + 1}, {"Second weapons", kShowOnly + 2}, {"Only those you don't have", kShowOnly + 3}},
                m_show != rg::toady::logic::Show::All ? static_cast<int>(m_show) + 1 : m_owner >= 0 ? 1 : 0);
            return;
        }
        if (pressed.triangle)
        {
            go(game, 0u, 0u);
            return;
        }
        if (row >= m_shown.size() || m_view.tab == kGuideTab)
            return;
        const PageEntry &e = m_entries[m_shown[row]];
        if (pressed.square)
        {
            game.sound(kSoundYes);
            if (m_tracked.erase(e.result.id) == 0u)
            {
                m_tracked.insert(e.result.id);
                say("Tracked: its steps are in the Tracked tab.", Tone::Gold);
            }
            else
                say("No longer tracked.", Tone::Dim);
            keepTracked();
            renew(game);
        }
        else if (pressed.cross && e.ready)
        {
            game.sound(kSoundYes);
            ask("Feed " + e.a.name + " and " + e.b.name + " to Toady?", {{"Feed them", kFeed}, {"Not now", kNo}});
        }
        else if (pressed.cross && stored(e))
        {
            game.sound(kSoundYes);
            ask("Bring it from storage to your bag?", {{"Bring it", kFetch}, {"Not now", kNo}});
        }
        else if (pressed.cross)
        {
            game.sound(kSoundNo);
            say("Not ready yet: see what is still to do.", Tone::Bad);
        }
    }
    void answered(const Game &game, int answer) override
    {
        const size_t row = static_cast<size_t>(m_view.row);
        if (answer == kOneFighter)
        {
            // Those met already: the others stay a surprise.
            std::vector<std::pair<std::string, int>> answers;
            int at = 0;
            for (int n = 0; n < kOwnerCount; ++n)
                if (m_charas[static_cast<size_t>(n)])
                {
                    at = n == m_owner ? static_cast<int>(answers.size()) : at;
                    answers.push_back({m_names[static_cast<size_t>(n)], kFighter + n});
                }
            if (!answers.empty())
                ask("Whose weapons?", std::move(answers), at);
            return;
        }
        if (answer >= kEveryone)
        {
            using namespace rg::toady::logic;
            if (answer >= kFighter)
                m_owner = answer - kFighter;
            else if (answer >= kShowOnly)
                m_show = static_cast<Show>(answer - kShowOnly);
            else if (answer >= kSortBy)
            {
                sorting() = chosen(sorting(), static_cast<Sort>(answer - kSortBy));
                keepSorts();
            }
            else
            {
                m_owner = -1;
                m_show = Show::All;
            }
            m_view.row = 0;
            return; // the list is made anew after an answer
        }
        if (answer == kFeed && row < m_shown.size())
            go(game, m_entries[m_shown[row]].a.id, m_entries[m_shown[row]].b.id);
        else if (answer == kFetch && row < m_shown.size())
        {
            const PageEntry &e = m_entries[m_shown[row]];
            bool all = true;
            for (const PagePart *p : {&e.a, &e.b})
                if (p->stack && !p->inBag)
                    all = game.toBag(p->stack) && all;
            say(all ? "It is in your bag now." : "Your bag is full.", all ? Tone::Good : Tone::Bad);
            m_known = false;
            rg::alchemaxalmanac::pageStarts();
            learn(game);
        }
    }
    void go(const Game &game, uint16_t a, uint16_t b)
    {
        if (game.get<uint8_t>(game.word(game.data() + 0x20u) + 0x24Cu) & 1u)
        {
            game.sound(kSoundNo);
            say("Not right now.", Tone::Bad);
            return;
        }
        game.sound(kSoundYes);
        rg::alchemaxalmanac::visitFromMenu(a, b);
        leaveFor(Exit::Items);
        m_done = true;
    }
};

} // namespace

bool toadyNews(const Game &game)
{
    std::set<uint16_t> tracked;
    std::ifstream in(PS2Runtime::getIoPaths().mcRoot / "toady-tracked.txt");
    unsigned id = 0u;
    while (in >> std::hex >> id)
        tracked.insert(static_cast<uint16_t>(id));
    return !tracked.empty() && rg::alchemaxalmanac::anyReady(game.rdram, game.ctx, game.runtime, tracked);
}

std::unique_ptr<Page> makeToadyPage() { return std::make_unique<ToadyPage>(); }

} // namespace rg::menupages
