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
    int m_owner = -1; // whose weapons the Almanac shows; -1 everyone's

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
    // What it becomes stays a secret until both weapons are the player's, as in his Almanac.
    static bool named(const PageEntry &e) { return (e.a.owned && e.b.owned) || e.result.owned; }

    void begin(const Game &game) override
    {
        m_view.title = "Toady";
        m_view.picture = 1;
        m_view.tabs = {"Ready", "Almost Ready", "Almanac", "Tracked", "How It Works"};
        m_known = false;
        m_owner = -1;
        readTracked();
        // Whose each weapon is, from one of theirs: ItemFindOwnerChara, and its own name.
        for (const uint32_t stack : game.stacks())
        {
            const uint32_t def = game.word(stack + 0x10u);
            const int kind = game.get<int8_t>(def + 2u), n = game.get<int16_t>(def + 8u) - 0x2AF9;
            if (!def || (kind != 0 && kind != 1) || n < 0 || n >= kOwnerCount || !m_names[static_cast<size_t>(n)].empty())
                continue;
            if (const uint32_t chara = game.call(0x003D4D80u, {stack, 0u}))
                m_names[static_cast<size_t>(n)] = game.text(game.ask(chara, 0x60u), 16u);
        }
        for (size_t n = 0; n < m_names.size(); ++n)
            if (m_names[n].empty())
                m_names[n] = "Someone new"; // not met yet
        learn(game);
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
            const int near = nearness(fusion(e));
            if ((m_view.tab == kReadyTab && e.ready) || (m_view.tab == kAlmostTab && !e.ready && near >= kMissingOne) ||
                (m_view.tab == kAllTab && (m_owner < 0 || e.owner == m_owner)) || (m_view.tab == kTrackedTab && m_tracked.count(e.result.id)))
                m_shown.push_back(i);
        }
        if (m_view.tab != kAllTab)
            std::stable_sort(m_shown.begin(), m_shown.end(), [&](size_t x, size_t y) {
                const PageEntry &a = m_entries[x], &b = m_entries[y];
                const int nearA = nearness(fusion(a)), nearB = nearness(fusion(b));
                return nearA != nearB ? nearA > nearB : gain(a) > gain(b);
            });
        for (const size_t i : m_shown)
        {
            const PageEntry &e = m_entries[i];
            const bool known = named(e), tracked = m_tracked.count(e.result.id) != 0u;
            GamePageItem row{e.result.icon, !known, known ? e.result.name : "? ? ?", "", Tone::Dim, -1.0f};
            if (e.ready)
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
            m_view.empty = {{"You track no weapon yet."}, {"Press (#) on any weapon in the other tabs, and its steps stay here.", Tone::Dim}};
        else
            m_view.empty = {{"Nothing here."}};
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
    void beside(const Game &) override
    {
        const size_t row = static_cast<size_t>(m_view.row);
        if (m_view.tab == kGuideTab)
        {
            guide(row);
            return;
        }
        m_view.keys = m_view.tab == kAllTab ? "(A) " + (m_owner < 0 ? std::string("Everyone") : m_names[static_cast<size_t>(m_owner)]) + "   (O) Back" : "(A) Visit Toady   (O) Back";
        if (row >= m_shown.size())
            return;
        const PageEntry &e = m_entries[m_shown[row]];
        m_view.keys = std::string(e.ready ? "(X) Fuse   " : stored(e) ? "(X) Take out of storage   " : "") + (m_tracked.count(e.result.id) ? "(#) Stop tracking   " : "(#) Track   ") + m_view.keys;
        m_view.heading = owner(e) + (e.subWeapon ? "'s second weapon" : "'s weapon");
        GamePageItem result{e.result.icon, !named(e), named(e) ? e.result.name : "? ? ?", "", Tone::Good, -1.0f};
        if (named(e))
            result.note = "Attack " + std::to_string(e.result.attack);
        m_view.parts = {picture(e.a), picture(e.b), result};
        auto &lines = m_view.lines;
        if (named(e))
        {
            const int by = gain(e);
            lines.push_back({"Attack " + std::to_string(e.a.attack) + " and " + std::to_string(e.b.attack) + " become " +
                                 std::to_string(e.result.attack) + (by ? std::string("  (") + (by > 0 ? "+" : "") + std::to_string(by) + ")" : ""),
                             by > 0 ? Tone::Good : by < 0 ? Tone::Bad : Tone::Plain});
            if (by < 0)
                lines.push_back({"Weaker at first than the one you give up. Fuse it only if you want this weapon.", Tone::Dim});
        }
        if (e.ready)
        {
            lines.push_back({"Both are seasoned. Press (X) and Toady eats them."});
            lines.push_back({"The two weapons are gone afterwards.", Tone::Dim});
        }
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

    static constexpr const char *kGuideNames[] = {"Fusing weapons", "Seasoning", "Keeping track"};
    void guide(size_t row)
    {
        static const std::vector<std::vector<GamePageLine>> kPages = {
            {{"Toady eats two weapons and gives you a new one."},
             {"Ready lists what he can make with what you carry. Press (X) and it is done."},
             {"Both weapons are gone afterwards, so look at what you gain first.", Tone::Gold},
             {"He only takes weapons from your bag, not from storage."}},
            {{"He wants weapons seasoned by well-use: fight with them until their bar is full."},
             {"Some weapons are too rich for him. His big brother takes those."}},
            {{"Press (#) on any weapon to track it. Tracked shows each step: what to find, what to season."},
             {"When something it needs can be fused too, it says from what."},
             {"The Almanac has every weapon he can make. What you can't make yet stays ? ? ?.", Tone::Gold}}};
        m_view.keys = "(A) Visit Toady   (O) Back";
        if (row < kPages.size())
        {
            m_view.heading = kGuideNames[row];
            m_view.lines = kPages[row];
        }
    }

    void press(const Game &game, const Buttons &pressed) override
    {
        const size_t row = static_cast<size_t>(m_view.row);
        if (pressed.triangle && m_view.tab == kAllTab)
        {
            game.sound(kSoundMove);
            do
                m_owner = m_owner + 1 >= kOwnerCount ? -1 : m_owner + 1;
            while (m_owner >= 0 && std::none_of(m_entries.begin(), m_entries.end(), [&](const PageEntry &e) { return e.owner == m_owner; }));
            m_view.row = 0;
            renew(game);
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
            ask("Feed " + e.a.name + " and " + e.b.name + " to Toady?", {{"Feed them", 1}, {"Not now", 0}});
        }
        else if (pressed.cross && stored(e))
        {
            game.sound(kSoundYes);
            ask("Bring it from storage to your bag?", {{"Bring it", 2}, {"Not now", 0}});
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
        if (answer == 1 && row < m_shown.size())
            go(game, m_entries[m_shown[row]].a.id, m_entries[m_shown[row]].b.id);
        else if (answer == 2 && row < m_shown.size())
        {
            const PageEntry &e = m_entries[m_shown[row]];
            bool all = true;
            for (const PagePart *p : {&e.a, &e.b})
                if (p->stack && !p->inBag)
                    all = game.toBag(p->stack) && all;
            say(all ? "It is in your bag now." : "Your bag is full.", all ? Tone::Good : Tone::Bad);
            m_known = false;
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
        leaveFor(Exit::Items, a ? "Toady opens wide..." : "Calling Toady...");
        m_done = true;
    }
};

} // namespace

std::unique_ptr<Page> makeToadyPage() { return std::make_unique<ToadyPage>(); }

} // namespace rg::menupages
