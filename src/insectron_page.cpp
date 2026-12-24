#include <array>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "insect_care.h"
#include "insect_team.h"
#include "insectron_logic.h"
#include "menu_page_base.h"

// Insectron: the traps wherever they are, what lives where the party stands, and the Insectors
// in the cages. What it does is done by the functions the game's own screens use for it.
namespace rg::menupages
{
namespace
{

constexpr uint32_t kPlaces = 5u;                         // a cage holds five
constexpr uint32_t kDefinition = 0x10u, kRecord = 0x18u; // of any item object
constexpr uint32_t kTrapFood = 2u, kTrapCaught = 4u, kTrapPlaced = 0x7ECu;
constexpr uint32_t kCageRoom = 0x003D0210u, kCageItem = 0x003CFB30u, kCageRemove = 0x003CFDE0u;
constexpr uint32_t kUnplace = 0x003D0A70u, kRecall = 0x003D0A20u, kClearCatch = 0x003D0960u;
constexpr uint32_t kClearFood = 0x003D0C00u, kSetFood = 0x003D0C30u;
constexpr uint32_t kTakeCatch = 0x003CFEA0u; // (cage, trap): the Insector, in the cage
constexpr uint32_t kIsFood = 0x003D45B0u, kRollCatches = 0x003E8510u;
constexpr uint32_t kInsectData = 0x0040E0B0u, kApplyItem = 0x003CF310u;
constexpr uint32_t kStackCount = 0x14u;
// Pairing, as the cage's own menu does it once its item is used on two (kApplyItem).
constexpr uint32_t kUsable = 0x003CF910u, kBreed = 0x003CF0C0u, kClearPair = 0x003CF2F0u, kClearMessages = 0x003CEED0u;
constexpr uint32_t kMoveInsect = 0x003CFD50u, kSwapInsects = 0x003CFCB0u, kFindKind = 0x0040C6B0u;
constexpr uint32_t kCreateInsect = 0x003CFF30u, kSetAdult = 0x003D11B0u, kAddItem = 0x003C6540u; // for a test
constexpr int kPairItemKind = 0xD, kPairItemFamily = 0x515, kPairMessage = 2;
// An Insector's virtuals.
constexpr uint32_t kGetName = 0x118u, kLifeMost = 0x138u, kLifeLeft = 0x13Cu, kHpMost = 0x154u, kSatiety = 0x164u,
                   kAttack = 0x170u, kDefense = 0x17Cu, kSex = 0x19Cu, kAdult = 0x1A0u, kLevel = 0x1A4u,
                   kNextExp = 0x1ACu, kExp = 0x1B4u, kMaxLevel = 0x1C0u;
constexpr uint32_t kSatietyMost = 0x00465D80u;
// Setting a trap, as Items' Setup does it (MenuItemCommandSelectState): the item and a mark in
// the item grid's record, then the menu closes into the placing.
constexpr uint32_t kGrid = 0x00482374u, kGridItem = 0x6Cu, kGridPlacing = 0x70u;
constexpr uint32_t kLocationGroup = 0x003CB150u, kStandsStill = 0x002F5270u, kRoomForTrap = 0x002B0990u;
constexpr int kBeetle = -3; // the overlay's beetle: Insectors have no item picture
constexpr int kInsectorKind = 20; // among the item definitions' kinds
constexpr uint16_t kPicky = 0x424Au, kLure = 0x410Du;

enum Answer : int
{
    kNo = 0,
    kCollect,
    kAskPickUp,
    kPickUp,
    kPlace,
    kPlaceHere,
    kFood,
    kAskEmpty,
    kEmpty,
    kAskLetGo,
    kRelease,
    kFeed,
    kTeam,
    kPartner,
    kPair
};

class InsectronPage final : public Page
{
    enum Tab
    {
        kTrapsTab,
        kHereTab,
        kMineTab,
        kPairsTab,
        kAllTab,
        kGuideTab
    };
    enum Choosing
    {
        kNothing,
        kForTrap,
        kForInsector
    };
    struct Insector
    {
        uint32_t object = 0, cage = 0;
        int cageNumber = 0;
    };
    struct Food
    {
        uint32_t stack = 0;
        uint16_t id = 0;
        int count = 0;
    };
    // A grown female and a grown male, and what they would make.
    struct Couple
    {
        Insector she, he;
        uint16_t child = 0;
        bool special = false;
        rg::insectron::logic::PairWorth worth;
        int hp = 0, attack = 0, defense = 0;
    };
    std::vector<Couple> m_pairs;
    size_t m_goodPairs = 0u; // of all, those for a kind not had yet
    rg::insectron::logic::Had m_pairShow = rg::insectron::logic::Had::All;
    uint32_t m_partner = 0u; // an Insector whose pairs alone are shown
    std::vector<rg::insectron::logic::Special> m_specials;
    std::map<std::array<int, 4>, uint16_t> m_kinds; // the game's look-ups, once each
    uint16_t m_pairItem = 0u;
    std::vector<rg::insectteam::Member> m_team;
    std::vector<uint32_t> m_traps, m_cages;
    std::vector<Insector> m_mine;
    std::vector<rg::insectcare::Visitor> m_here;
    std::vector<Food> m_foods;
    std::map<uint16_t, std::string> m_had; // every kind the player has had, and where from, kept beside the memory card
    std::vector<uint16_t> m_all;           // every kind there is
    std::vector<uint16_t> m_allShown;
    rg::insectron::logic::Sort m_sort = rg::insectron::logic::Sort::Cage;
    rg::insectron::logic::Show m_show = rg::insectron::logic::Show::All;
    rg::insectron::logic::Had m_hereShow = rg::insectron::logic::Had::All, m_allShow = rg::insectron::logic::Had::All;
    bool m_anyMine = false;
    bool m_hadRead = false, m_ready = false;
    int m_compare = -1; // an Insector to compare the others with
    Choosing m_choosing = kNothing;
    uint32_t m_bestTrap = 0u;
    size_t m_target = 0u; // the trap or the Insector the question or the food is for

    static std::filesystem::path hadFile() { return PS2Runtime::getIoPaths().mcRoot / "insectors-had.txt"; }
    // A line each: the kind, then the place it was caught at when that is known.
    void had(uint16_t id, const std::string &where = {})
    {
        if (!std::exchange(m_hadRead, true))
        {
            std::ifstream in(hadFile());
            std::string line;
            while (std::getline(in, line))
            {
                std::istringstream words(line);
                unsigned kind = 0u;
                std::string at;
                if (words >> std::hex >> kind)
                {
                    std::getline(words >> std::ws, at);
                    std::string &kept = m_had[static_cast<uint16_t>(kind)];
                    if (kept.empty())
                        kept = at;
                }
            }
        }
        if (id == 0u || (m_had.count(id) && (where.empty() || !m_had[id].empty())))
            return;
        m_had[id] = where;
        std::ofstream(hadFile(), std::ios::app) << std::hex << id << ' ' << where << '\n';
    }
    bool known(uint16_t id) const { return m_had.count(id) != 0u; }
    // Its model's file: the Insector's data (+4) names its family's, whose +8 is the name.
    // With its rank's own parts and its own colour (0 for the family's usual one).
    static std::string model(const Game &game, uint32_t insectorDef, int colour)
    {
        const uint32_t data = insectorDef ? game.call(kInsectData, {insectorDef}) : 0u;
        const std::string name = data ? game.text(game.word(game.word(game.word(data + 4u) + 4u) + 8u), 16u) : std::string();
        return name.empty() ? name
                            : "insect\\chara\\" + name + "#" + std::to_string(game.get<int8_t>(insectorDef + 3u)) + "#" +
                                  std::to_string(game.get<uint16_t>(insectorDef + 4u)) + "#" + std::to_string(colour);
    }
    static GamePageItem insect(const Game &game, uint32_t d, bool seen, std::string name, std::string note, Tone tone,
                               int colour = 0)
    {
        return {kBeetle, !seen, std::move(name), std::move(note), tone, -1.0f, model(game, d, colour)};
    }

    static bool adult(const Game &game, uint32_t insector) { return (game.ask(insector, kAdult) & 0xFFu) != 0u; }
    static bool female(const Game &game, uint32_t insector) { return (game.ask(insector, kSex) & 0xFFu) == 1u; }
    static int rank(const Game &game, uint32_t d) { return game.get<int8_t>(d + 3u); }
    static rg::insectteam::Member member(const Game &game, uint32_t insector)
    {
        return {game.get<int16_t>(insector + 4u), game.id(def(game, insector))};
    }
    bool inTeam(const Game &game, uint32_t insector) const
    {
        return std::find(m_team.begin(), m_team.end(), member(game, insector)) != m_team.end();
    }
    void leavesTeam(const Game &game, uint32_t insector)
    {
        const auto at = std::find(m_team.begin(), m_team.end(), member(game, insector));
        if (at == m_team.end())
            return;
        m_team.erase(at);
        rg::insectteam::keep(m_team);
    }
    static uint32_t def(const Game &game, uint32_t object) { return game.word(object + kDefinition) & 0x1FFFFFFFu; }
    static uint32_t record(const Game &game, uint32_t object) { return game.word(object + kRecord) & 0x1FFFFFFFu; }
    static bool placed(const Game &game, uint32_t trap)
    {
        return game.get<float>(record(game, trap) + kTrapPlaced) >= 0.0f;
    }
    static uint16_t held(const Game &game, uint32_t trap, uint32_t field)
    {
        return static_cast<uint16_t>(std::max<int>(0, game.get<int16_t>(record(game, trap) + field)));
    }
    static uint16_t caught(const Game &game, uint32_t trap) { return held(game, trap, kTrapCaught); }
    static uint16_t food(const Game &game, uint32_t trap) { return held(game, trap, kTrapFood); }
    static std::string place(const Game &game, uint32_t trap)
    {
        const std::string at = rg::insectcare::trapPlace(game.rdram, record(game, trap));
        return at.empty() ? "set out earlier" : at;
    }
    static std::array<uint16_t, 3> likes(const Game &game, uint32_t insectorDef)
    {
        const uint32_t data = insectorDef ? game.call(kInsectData, {insectorDef}) : 0u;
        return {game.get<uint16_t>(data + 0x2Au), game.get<uint16_t>(data + 0x26u), game.get<uint16_t>(data + 0x28u)};
    }
    static std::string itemName(const Game &game, uint16_t id) { return game.name(game.definition(id)); }
    static int number(const Game &game, uint32_t object, uint32_t slot)
    {
        return static_cast<int32_t>(game.ask(object, slot));
    }
    static int colourOf(const Game &game, uint32_t insector) { return static_cast<int32_t>(game.ask(insector, 0x128u)); }
    static std::string nameOf(const Game &game, uint32_t insector)
    {
        const uint32_t to = callScratch(game.ctx);
        std::memset(game.rdram + (to & 0x1FFFFFFFu), 0, 32u);
        game.ask(insector, kGetName, {to});
        std::string name = game.text(to, 16u);
        name.erase(name.find_last_not_of(' ') + 1u);
        return name;
    }

    void gather(const Game &game)
    {
        m_traps = game.gear(kCastTrap);
        m_cages = game.gear(kCastCage);
        m_mine.clear();
        for (size_t n = 0; n < m_cages.size(); ++n)
        {
            const uint32_t cage = m_cages[n];
            for (uint32_t at = 0; at < kPlaces; ++at)
                if (const uint32_t object = game.call(kCageItem, {cage, at}))
                {
                    m_mine.push_back({object, cage, static_cast<int>(n) + 1});
                    had(game.id(def(game, object)));
                }
        }
        m_foods.clear();
        for (const uint32_t stack : game.stacks())
            if (game.call(kIsFood, {stack}) & 0xFFu)
            {
                const uint16_t id = game.id(def(game, stack));
                const int count = std::max<int>(1, game.get<int16_t>(stack + kStackCount));
                const auto same = std::find_if(m_foods.begin(), m_foods.end(), [&](const Food &f) { return f.id == id; });
                if (same == m_foods.end())
                    m_foods.push_back({stack, id, count});
                else
                    same->count += count;
            }
    }
    uint32_t freeCage(const Game &game) const
    {
        for (const uint32_t cage : m_cages)
            if (static_cast<int32_t>(game.call(kCageRoom, {cage})) >= 0)
                return cage;
        return 0u;
    }

    void begin(const Game &game) override
    {
        m_view.title = "Insectron";
        m_view.picture = 0;
        m_view.tabs = {"Traps", "This Place", "Insectors", "Pairs", "Collection", "Guide"};
        m_compare = -1;
        m_partner = 0u;
        m_pairs.clear();
        m_team = rg::insectteam::load();
        m_choosing = kNothing;
        had(0u);
        gather(game);
        static const bool test = std::getenv("RG_TEST_INSECTS") != nullptr;
        if (test && m_mine.empty())
            testInsects(game);
        findHere(game);
    }
    // RG_TEST_INSECTS=1: empty cages get grown Insectors of every sixth kind, and the bag
    // three of what pairs them, to try the page on a test card.
    void testInsects(const Game &game)
    {
        catalogue(game);
        for (size_t i = 0; i < m_all.size(); i += 6u)
            if (const uint32_t cage = freeCage(game))
                if (const uint32_t made = game.call(kCreateInsect, {cage, m_all[i]}))
                    game.call(kSetAdult, {made, 1u});
        for (int i = 0; i < 3 && m_pairItem; ++i)
            game.call(kAddItem, {game.party(), m_pairItem, 0u, 1u, 0xFFFFFFFFu, 0u, 0u});
        gather(game);
        std::fprintf(stderr, "[pages] test: %zu Insectors in %zu cages, pairing item %04X\n", m_mine.size(), m_cages.size(), m_pairItem);
    }
    void turned() override
    {
        m_choosing = kNothing;
        m_partner = 0u;
    }
    // The area's list, or what each food and each pair does, comes from the disc.
    int needs() const { return m_view.tab == kMineTab || m_view.tab == kPairsTab || m_view.tab == kAllTab ? 5 : 4; }
    bool changed(const Game &game) override
    {
        const bool ready = game.loaded(needs());
        return std::exchange(m_ready, ready) != ready;
    }

    // --- The lists.

    void list(const Game &game) override
    {
        m_ready = game.loaded(needs());
        gather(game);
        if (m_view.tab == kMineTab)
            arrange(game);
        else if (m_view.tab == kPairsTab || m_view.tab == kAllTab)
            findPairs(game);
        else
            findHere(game);
        if (m_choosing != kNothing)
            listFoods(game);
        else if (m_view.tab == kTrapsTab)
            listTraps(game);
        else if (m_view.tab == kHereTab)
            listHere(game);
        else if (m_view.tab == kMineTab)
            listMine(game);
        else if (m_view.tab == kPairsTab)
            listPairs(game);
        else if (m_view.tab == kAllTab)
            listAll(game);
        else
            for (const char *name : kGuideNames)
                m_view.rows.push_back({-2, false, name, "", Tone::Dim, -1.0f});
    }
    void listTraps(const Game &game)
    {
        for (const uint32_t trap : m_traps)
        {
            GamePageItem row;
            row.icon = game.icon(def(game, trap));
            row.name = game.name(def(game, trap));
            const bool out = placed(game, trap);
            row.tone = Tone::Dim;
            if (caught(game, trap))
            {
                row.note = "Caught one!" + (out ? " " + place(game, trap) : std::string());
                row.tone = Tone::Gold;
            }
            else if (!out)
                row.note = std::string(game.inBag(trap) ? "In your bag" : "In storage") + (food(game, trap) ? ", ready to set" : "");
            else if (food(game, trap))
                row.note = "Waiting: " + place(game, trap);
            else
            {
                row.note = "Bait eaten: " + place(game, trap);
                row.tone = Tone::Bad;
            }
            m_view.rows.push_back(std::move(row));
        }
        m_view.empty = {{"You have no traps."}};
    }
    bool m_listed = false;
    void findHere(const Game &game)
    {
        m_here.clear();
        m_listed = false;
        m_bestTrap = 0u;
        int most = -1;
        for (const uint32_t trap : m_traps)
        {
            std::vector<rg::insectcare::Visitor> kinds;
            rg::insectcare::visitorsHere(game.rdram, game.ctx, game.runtime, def(game, trap), kLure, kinds, &m_listed);
            int sum = 0;
            for (const auto &kind : kinds)
                sum += std::max(0, kind.chance);
            if (sum > most)
            {
                most = sum;
                m_bestTrap = trap;
                m_here = std::move(kinds);
            }
        }
    }
    void listHere(const Game &game)
    {
        const size_t all = m_here.size();
        m_here.erase(std::remove_if(m_here.begin(), m_here.end(),
                                    [&](const auto &kind) { return !rg::insectron::logic::shows(m_hereShow, known(kind.id)); }),
                     m_here.end());
        for (const auto &kind : m_here)
        {
            const uint32_t d = game.definition(kind.id);
            const bool seen = known(kind.id);
            const char *note = kind.chance <= 0 ? "Slips out of all your traps" : seen ? "You have had this one" : "Not caught yet";
            m_view.rows.push_back(insect(game, d, seen, seen ? game.name(d) : "? ? ?", note, kind.chance > 0 && !seen ? Tone::Gold : Tone::Dim));
        }
        if (!m_ready)
            m_view.empty = {{"Looking around...", Tone::Dim}};
        else if (!m_listed)
            m_view.empty = {{"No Insectors live in this area."}, {"Try a planet's fields, forests and ruins.", Tone::Dim}};
        else if (all > 0u)
            m_view.empty = {{m_hereShow == rg::insectron::logic::Had::New ? "You have had every Insector that lives here!" : "You have had none of those here yet.", Tone::Good}};
        else
            m_view.empty = {{"Nothing lives right here."},
                            {"Walk a little further and look again: each spot has its own.", Tone::Dim}};
    }
    // Those shown, in the order chosen.
    void arrange(const Game &game)
    {
        using namespace rg::insectron::logic;
        m_anyMine = !m_mine.empty();
        m_mine.erase(std::remove_if(m_mine.begin(), m_mine.end(),
                                    [&](const Insector &one) {
                                        return !shows(m_show, adult(game, one.object), female(game, one.object), inTeam(game, one.object));
                                    }),
                     m_mine.end());
        if (m_sort == Sort::Name)
            std::stable_sort(m_mine.begin(), m_mine.end(), [&](const Insector &a, const Insector &b) { return nameOf(game, a.object) < nameOf(game, b.object); });
        else if (m_sort == Sort::Rank)
            std::stable_sort(m_mine.begin(), m_mine.end(), [&](const Insector &a, const Insector &b) { return rank(game, def(game, a.object)) > rank(game, def(game, b.object)); });
        else if (m_sort != Sort::Cage)
        {
            const uint32_t slot = m_sort == Sort::Level ? kLevel : m_sort == Sort::Hp ? kHpMost : m_sort == Sort::Attack ? kAttack : kDefense;
            std::stable_sort(m_mine.begin(), m_mine.end(), [&](const Insector &a, const Insector &b) { return number(game, a.object, slot) > number(game, b.object, slot); });
        }
    }
    void listMine(const Game &game)
    {
        for (const Insector &one : m_mine)
        {
            const uint32_t d = def(game, one.object);
            const bool team = inTeam(game, one.object);
            m_view.rows.push_back(insect(game, d, true, nameOf(game, one.object),
                                         game.name(d) + ", level " + std::to_string(number(game, one.object, kLevel)) + (team ? ", in your team" : ""),
                                         team ? Tone::Gold : Tone::Dim, colourOf(game, one.object)));
        }
        if (m_anyMine && m_show == rg::insectron::logic::Show::Team)
            m_view.empty = {{"You have no tournament team yet."}, {"Choose an Insector and put it in: five make a team.", Tone::Dim}};
        else if (m_anyMine)
            m_view.empty = {{"None of those in your cages."}};
        else
            m_view.empty = {{"Your cages are empty."},
                            {"Catch Insectors with your traps: This Place shows what lives where you stand.", Tone::Dim}};
    }
    // Every grown female with every grown male: what the game would make of them.
    void findPairs(const Game &game)
    {
        using namespace rg::insectron::logic;
        m_pairs.clear();
        m_goodPairs = 0u;
        if (!m_ready)
            return;
        if (m_specials.empty())
        {
            const uint32_t table = game.word(game.word(game.word(0x004838ECu) + 0x9Cu) + 0x14u), iterator = callScratch(game.ctx);
            if (table)
                game.call(0x00370170u, {iterator, table + 0x88u});
            for (int n = 0; table && n < 1024; ++n)
            {
                const uint32_t entry = game.call(0x00370040u, {iterator});
                if (!entry)
                    break;
                m_specials.push_back({game.get<uint16_t>(entry + 2u), game.get<uint16_t>(entry + 4u), game.get<uint16_t>(entry + 6u)});
            }
        }
        struct Grown
        {
            Insector one;
            Parent as;
            int hp, attack, defense;
        };
        std::vector<Grown> grown;
        for (const Insector &one : m_mine)
        {
            const uint32_t o = one.object, d = def(game, o);
            if (adult(game, o))
                grown.push_back({one,
                                 {game.id(d), game.get<int8_t>(d + 2u), rank(game, d), game.get<uint16_t>(d + 4u), game.get<int16_t>(d + 6u), female(game, o)},
                                 number(game, o, kHpMost), number(game, o, kAttack), number(game, o, kDefense)});
        }
        const uint32_t table = game.word(game.word(game.word(game.data() + 8u) + 0x40u) + 8u);
        const auto find = [&](int kind, uint16_t family, int rank, int variety) -> uint16_t {
            const std::array<int, 4> key{kind, family, rank, variety};
            const auto had = m_kinds.find(key);
            if (had != m_kinds.end())
                return had->second;
            const uint32_t d = game.call(kFindKind, {table, static_cast<uint32_t>(kind), family, static_cast<uint32_t>(rank), static_cast<uint32_t>(variety)});
            return m_kinds[key] = game.id(d & 0x1FFFFFFFu);
        };
        for (const Grown &she : grown)
            for (const Grown &he : grown)
            {
                if (!she.as.female || he.as.female)
                    continue;
                Couple pair{she.one, he.one};
                pair.child = child(m_specials, she.as, he.as, find);
                if (!pair.child)
                    continue;
                pair.special = std::any_of(m_specials.begin(), m_specials.end(), [&](const Special &s) {
                    return (s.a == she.as.id && s.b == he.as.id) || (s.a == he.as.id && s.b == she.as.id);
                });
                pair.hp = inherited(she.hp, he.hp);
                pair.attack = inherited(she.attack, he.attack);
                pair.defense = inherited(she.defense, he.defense);
                pair.worth = {known(pair.child), rank(game, game.definition(pair.child)), pair.hp + pair.attack + pair.defense};
                m_goodPairs += pair.worth.known ? 0u : 1u;
                m_pairs.push_back(pair);
            }
        std::stable_sort(m_pairs.begin(), m_pairs.end(), [](const Couple &a, const Couple &b) { return better(a.worth, b.worth); });
    }
    void listPairs(const Game &game)
    {
        using namespace rg::insectron::logic;
        const bool any = !m_pairs.empty();
        m_pairs.erase(std::remove_if(m_pairs.begin(), m_pairs.end(),
                                     [&](const Couple &pair) {
                                         return !shows(m_pairShow, pair.worth.known) ||
                                                (m_partner && pair.she.object != m_partner && pair.he.object != m_partner);
                                     }),
                      m_pairs.end());
        for (const Couple &pair : m_pairs)
        {
            const uint32_t d = game.definition(pair.child);
            const bool seen = pair.worth.known;
            m_view.rows.push_back(insect(game, d, seen, seen ? game.name(d) : "? ? ?",
                                         nameOf(game, pair.she.object) + " + " + nameOf(game, pair.he.object), seen ? Tone::Dim : Tone::Gold));
        }
        if (!m_ready)
            m_view.empty = {{"Looking at your Insectors...", Tone::Dim}};
        else if (any)
            m_view.empty = {{m_partner ? "Nobody here to pair it with." : "No pairs like that."}, {"Show turns through the others.", Tone::Dim}};
        else
            m_view.empty = {{"A pair is a grown male and a grown female."}, {"Feed your larvae until they grow up.", Tone::Dim}};
    }
    // The item that pairs them, one the party has (0 none), and what it is called.
    uint32_t pairItem(const Game &game)
    {
        for (const uint32_t stack : game.stacks())
            if (const uint32_t d = def(game, stack); d && game.get<int8_t>(d + 2u) == kPairItemKind && game.get<uint16_t>(d + 4u) == kPairItemFamily)
                return stack;
        return 0u;
    }
    void besidePair(const Game &game, const Couple &pair)
    {
        const uint32_t d = game.definition(pair.child);
        const bool seen = pair.worth.known;
        const auto parent = [&](const Insector &one, const char *sex) {
            const uint32_t k = def(game, one.object);
            return insect(game, k, true, nameOf(game, one.object), game.name(k) + ", " + sex, Tone::Dim, colourOf(game, one.object));
        };
        const int before = std::max(rank(game, def(game, pair.she.object)), rank(game, def(game, pair.he.object)));
        m_view.heading = !seen ? "A good pair: one you never had!" : pair.worth.rank > before ? "A good pair: a higher rank" : "A pair";
        m_view.parts = {parent(pair.she, "female"), parent(pair.he, "male"),
                        insect(game, d, seen, seen ? game.name(d) : "? ? ?", "Rank " + std::to_string(pair.worth.rank + 1), seen ? Tone::Dim : Tone::Gold)};
        auto &lines = m_view.lines;
        if (pair.special)
            lines.push_back({"Only these two kinds make this one.", Tone::Gold});
        lines.push_back({"It starts with the best of both, a little less. About:", Tone::Dim});
        lines.push_back({"HP " + std::to_string(pair.hp) + " or more", Tone::Plain, std::min(1.0f, static_cast<float>(pair.hp) / 255.0f)});
        lines.push_back({"Attack " + std::to_string(pair.attack) + " or more", Tone::Plain, std::min(1.0f, static_cast<float>(pair.attack) / 127.0f)});
        lines.push_back({"Defense " + std::to_string(pair.defense) + " or more", Tone::Plain, std::min(1.0f, static_cast<float>(pair.defense) / 127.0f)});
        lines.push_back({"Both parents leave for good.", Tone::Bad});
        if (inTeam(game, pair.she.object) || inTeam(game, pair.he.object))
            lines.push_back({"One of them is in your tournament team.", Tone::Gold});
        if (const uint32_t item = pairItem(game))
        {
            lines.push_back({"Uses one " + game.name(def(game, item)) + ".", Tone::Dim});
            m_keys.push_back({"(X)", "Pair"});
        }
        else
        {
            catalogue(game);
            lines.push_back({"You need " + (m_pairItem ? itemName(game, m_pairItem) : std::string("an item")) + " to pair them.", Tone::Bad});
        }
    }
    // Both in one cage first, as the game's own menu has them.
    bool together(const Game &game, const Insector &she, const Insector &he)
    {
        if (she.cage == he.cage)
            return true;
        if (static_cast<int32_t>(game.call(kCageRoom, {she.cage})) >= 0)
            game.call(kMoveInsect, {he.cage, she.cage, he.object});
        else if (static_cast<int32_t>(game.call(kCageRoom, {he.cage})) >= 0)
            game.call(kMoveInsect, {she.cage, he.cage, she.object});
        else
            for (uint32_t at = 0; at < kPlaces; ++at)
                if (const uint32_t other = game.call(kCageItem, {she.cage, at}); other && other != she.object)
                {
                    game.call(kSwapInsects, {she.cage, other, he.cage, he.object});
                    break;
                }
        return cageOf(game, she.object) != 0u && cageOf(game, she.object) == cageOf(game, he.object);
    }
    uint32_t cageOf(const Game &game, uint32_t insector) const
    {
        for (const uint32_t cage : m_cages)
            for (uint32_t at = 0; at < kPlaces; ++at)
                if (game.call(kCageItem, {cage, at}) == insector)
                    return cage;
        return 0u;
    }
    void pairThem(const Game &game)
    {
        const size_t row = static_cast<size_t>(m_view.row);
        if (row >= m_pairs.size())
            return;
        const Couple pair = m_pairs[row];
        const uint32_t item = pairItem(game);
        if (!game.loaded(5) || !item)
        {
            say("One moment...", Tone::Dim);
            return;
        }
        if (!together(game, pair.she, pair.he))
        {
            refuse(game, "They can't be put in one cage.");
            return;
        }
        const uint32_t cage = cageOf(game, pair.she.object);
        if (!(game.call(kUsable, {cage, item, pair.she.object, pair.he.object}) & 0xFFu) ||
            !(game.call(kUsable, {cage, item, pair.he.object, pair.she.object}) & 0xFFu))
        {
            refuse(game, "One of them is too full just now. Try again later.");
            return;
        }
        const rg::insectteam::Member gone[] = {member(game, pair.she.object), member(game, pair.he.object)};
        if (!(game.call(kApplyItem, {cage, item, pair.she.object, pair.he.object}) & 0xFFu))
        {
            refuse(game, "They don't want to be paired.");
            return;
        }
        const uint32_t made = game.call(kBreed, {cage});
        game.call(kClearPair, {cage});
        game.call(kClearMessages, {cage, static_cast<uint32_t>(kPairMessage)});
        m_team.erase(std::remove_if(m_team.begin(), m_team.end(), [&](const auto &one) { return one == gone[0] || one == gone[1]; }), m_team.end());
        rg::insectteam::keep(m_team);
        m_partner = 0u;
        m_compare = -1;
        if (!made)
        {
            refuse(game, "Nothing came of it.");
            return;
        }
        game.sound(kSoundYes);
        const uint16_t id = game.id(def(game, made));
        std::fprintf(stderr, "[pages] paired: %04X, foretold %04X; HP %d attack %d defense %d, foretold %d %d %d\n", id, pair.child,
                     number(game, made, kHpMost), number(game, made, kAttack), number(game, made, kDefense), pair.hp, pair.attack, pair.defense);
        const bool first = !known(id);
        had(id);
        say(game.name(def(game, made)) + (first ? " is born, your first! It is called " : " is born! It is called ") + nameOf(game, made) + ".",
            first ? Tone::Gold : Tone::Good);
    }
    void catalogue(const Game &game)
    {
        if (m_all.empty())
        {
            // The item table's whole list (as the Almanac walks it), the Insectors of it.
            const uint32_t table = game.word(game.word(game.word(game.data() + 8u) + 0x40u) + 8u), list = table + 0x88u;
            const uint32_t methods = game.word(list);
            const int count = methods ? static_cast<int>(game.call(game.word(methods + 8u), {list})) : 0;
            for (int i = 0; i < count && i < 8192; ++i)
            {
                const uint32_t d = game.call(game.word(methods + 0xCu), {list, static_cast<uint32_t>(i)});
                if (d && game.get<int8_t>(d + 2u) == kInsectorKind)
                    m_all.push_back(game.id(d));
                else if (d && game.get<int8_t>(d + 2u) == kPairItemKind && game.get<uint16_t>(d + 4u) == kPairItemFamily)
                    m_pairItem = game.id(d);
            }
            std::sort(m_all.begin(), m_all.end());
        }
    }
    void listAll(const Game &game)
    {
        catalogue(game);
        m_allShown.clear();
        for (const uint16_t id : m_all)
        {
            const bool seen = known(id);
            if (!rg::insectron::logic::shows(m_allShow, seen))
                continue;
            m_allShown.push_back(id);
            const uint32_t d = game.definition(id);
            const std::string where = seen ? m_had.at(id) : std::string();
            const bool pair = !seen && madeBy(id);
            m_view.rows.push_back(insect(game, d, seen, seen ? game.name(d) : "? ? ?", pair ? "Two of yours can make it!" : !seen ? "Not caught yet" : where.empty() ? "You have had this one" : where, pair ? Tone::Gold : Tone::Dim));
        }
        m_view.empty = {{"None yet."}};
    }
    const Couple *madeBy(uint16_t id) const
    {
        const auto found = std::find_if(m_pairs.begin(), m_pairs.end(), [&](const Couple &pair) { return pair.child == id; });
        return found != m_pairs.end() ? &*found : nullptr;
    }
    void besideAll(const Game &game, uint16_t id)
    {
        const size_t had = static_cast<size_t>(std::count_if(m_all.begin(), m_all.end(), [&](uint16_t one) { return known(one); }));
        m_view.heading = "Caught " + std::to_string(had) + " of " + std::to_string(m_all.size());
        const uint32_t d = game.definition(id);
        const bool seen = known(id);
        m_view.parts = {insect(game, d, seen, seen ? game.name(d) : "? ? ?", "Rank " + std::to_string(game.get<int8_t>(d + 3u) + 1), Tone::Dim)};
        auto &lines = m_view.lines;
        if (!seen)
        {
            if (const Couple *pair = madeBy(id))
                lines.push_back({"Pair " + nameOf(game, pair->she.object) + " and " + nameOf(game, pair->he.object) + " to get it: see Pairs.", Tone::Gold});
            else
                lines.push_back({"You have not had this one yet. Catch it, or raise it by pairing others.", Tone::Dim});
            return;
        }
        if (const std::string &where = m_had.at(id); !where.empty())
            lines.push_back({"Caught at " + where, Tone::Gold});
        const std::string about = game.about(d);
        if (!about.empty())
            lines.push_back({about});
        const auto like = likes(game, d);
        if (like[0])
            lines.push_back({"Favourite food: " + itemName(game, like[0])});
        for (size_t i = 1; i < like.size(); ++i)
            if (like[i])
                lines.push_back({(i == 1 ? "Also likes " : "and ") + itemName(game, like[i]), Tone::Dim});
    }
    void listFoods(const Game &game)
    {
        if (m_choosing == kForInsector && m_target < m_mine.size())
        {
            // What it loves first.
            const auto like = likes(game, def(game, m_mine[m_target].object));
            const auto liking = [&](const Food &f) { return f.id == like[0] ? 0 : f.id == like[1] || f.id == like[2] ? 1 : 2; };
            std::stable_sort(m_foods.begin(), m_foods.end(), [&](const Food &a, const Food &b) { return liking(a) < liking(b); });
        }
        for (const Food &one : m_foods)
        {
            const uint32_t d = game.definition(one.id);
            GamePageItem row{game.icon(d), false, game.name(d), "You have " + std::to_string(one.count), Tone::Dim, -1.0f};
            if (m_choosing == kForInsector && m_target < m_mine.size())
            {
                const auto like = likes(game, def(game, m_mine[m_target].object));
                if (one.id == like[0])
                {
                    row.note = "Its favourite!";
                    row.tone = Tone::Gold;
                }
                else if (one.id == like[1] || one.id == like[2])
                {
                    row.note = "It likes this";
                    row.tone = Tone::Good;
                }
            }
            m_view.rows.push_back(std::move(row));
        }
        m_view.empty = {{"You have no Insector food."}};
    }

    // --- The chances.

    int chance(const rg::insectcare::Visitor &one, uint16_t with) const
    {
        // The rare lure is sure for all, unless the one Insector that only comes to it is here.
        if (with == kLure && one.chance > 0 &&
            std::none_of(m_here.begin(), m_here.end(), [](const auto &v) { return v.id == kPicky; }))
            return 100;
        return rg::insectron::logic::chance(one.chance, {one.foods[0], one.foods[1], one.foods[2]}, with);
    }
    int bestFood() const
    {
        std::vector<rg::insectron::logic::Kind> kinds;
        for (const auto &one : m_here)
            kinds.push_back({one.chance, {one.foods[0], one.foods[1], one.foods[2]}, known(one.id)});
        std::vector<uint16_t> foods;
        for (const Food &one : m_foods)
            foods.push_back(one.id);
        return rg::insectron::logic::bestFood(kinds, foods);
    }
    bool trapToSet(const Game &game) const
    {
        return std::any_of(m_traps.begin(), m_traps.end(),
                           [&](uint32_t trap) { return !placed(game, trap) && !caught(game, trap); });
    }

    // --- Beside the list.

    void beside(const Game &game) override
    {
        const size_t row = static_cast<size_t>(m_view.row);
        if (m_choosing != kNothing)
            besideFood(game, row);
        else if (m_view.tab == kTrapsTab && row < m_traps.size())
            besideTrap(game, m_traps[row]);
        else if (m_view.tab == kHereTab && row < m_here.size())
            besideKind(game, m_here[row]);
        else if (m_view.tab == kMineTab && row < m_mine.size())
            besideMine(game, m_mine[row], row);
        else if (m_view.tab == kPairsTab && row < m_pairs.size())
            besidePair(game, m_pairs[row]);
        else if (m_view.tab == kAllTab && row < m_allShown.size())
            besideAll(game, m_allShown[row]);
        else if (m_view.tab == kGuideTab)
            guide(row);
        if (m_choosing != kNothing)
            return;
        using namespace rg::insectron::logic;
        if (m_view.tab == kMineTab)
        {
            m_keys.push_back({"[l2]", "Sort", kSortNames[static_cast<int>(m_sort)]});
            m_keys.push_back({"[r2]", "Show", kShowNames[static_cast<int>(m_show)]});
        }
        else if (m_view.tab == kPairsTab)
            m_keys.push_back({"[r2]", "Show", m_pairShow == Had::Caught ? "Known" : kHadNames[static_cast<int>(m_pairShow)]});
        else if (m_view.tab == kHereTab || m_view.tab == kAllTab)
            m_keys.push_back({"[r2]", "Show", kHadNames[static_cast<int>(m_view.tab == kHereTab ? m_hereShow : m_allShow)]});
    }
    void besideTrap(const Game &game, uint32_t trap)
    {
        const bool out = placed(game, trap);
        const uint16_t in = caught(game, trap), with = food(game, trap);
        m_view.heading = out ? place(game, trap) : game.inBag(trap) ? "In your bag" : "In storage: it comes to your bag when you set it";
        auto &lines = m_view.lines;
        if (in)
        {
            const uint32_t d = game.definition(in);
            m_view.parts = {insect(game, d, true, game.name(d), known(in) ? "Waiting in the trap" : "New: you have not had one!", Tone::Gold,
                                    game.get<int32_t>(record(game, trap) + 0xCu))};
            lines.push_back({"Collect it from here: it goes into a cage, and the trap comes back to your bag."});
            if (!freeCage(game))
                lines.push_back({"Your cages are full. Let one go first, under Insectors.", Tone::Bad});
        }
        else
        {
            const uint32_t d = with ? game.definition(with) : 0u;
            if (d)
                m_view.parts = {{game.icon(d), false, game.name(d), "The food in it", Tone::Dim, -1.0f}};
            else
                m_view.parts = {{-1, false, "No food", out ? "Something ate it and got away" : "Nothing comes to an empty trap", Tone::Bad, -1.0f}};
            if (out && with)
                lines.push_back({"Go on playing, wherever you like. This page shows when something is caught."});
            else if (out)
                lines.push_back({"Pick the trap up to use it again."});
            else if (with)
                lines.push_back({"Ready. Set it up where you stand, and it catches while you play."});
            else
                lines.push_back({"Choose its food, then set it up. This Place tells you which food is best here."});
        }
        m_keys.push_back({"(X)", in ? "Collect" : "Choose"});
        if (caughtCount(game) > 1)
            m_keys.push_back({"(A)", "Collect", "all"});
    }
    int caughtCount(const Game &game) const
    {
        return static_cast<int>(std::count_if(m_traps.begin(), m_traps.end(), [&](uint32_t trap) { return caught(game, trap) != 0u; }));
    }
    void besideKind(const Game &game, const rg::insectcare::Visitor &one)
    {
        const uint32_t d = game.definition(one.id);
        const bool seen = known(one.id);
        m_view.parts = {insect(game, d, seen, seen ? game.name(d) : "? ? ?", seen ? "You have had this one" : "Not caught yet", seen ? Tone::Dim : Tone::Gold)};
        auto &lines = m_view.lines;
        if (one.chance <= 0)
        {
            lines.push_back({"It slips out of every trap you have. Another kind may hold it.", Tone::Bad});
            return;
        }
        std::vector<std::pair<int, uint16_t>> foods;
        for (const Food &food : m_foods)
            foods.push_back({chance(one, food.id), food.id});
        std::stable_sort(foods.begin(), foods.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
        if (foods.empty())
            lines.push_back({"You have no food for a trap.", Tone::Bad});
        else
            lines.push_back({"Its chance, with the food you have:", Tone::Dim});
        for (size_t i = 0; i < foods.size() && i < 4u; ++i)
            lines.push_back({itemName(game, foods[i].second) + "  " + std::to_string(foods[i].first) + "%",
                             foods[i].first >= 100 ? Tone::Good : Tone::Plain, static_cast<float>(foods[i].first) / 100.0f});
        if (known(one.id) && one.foods[0])
            lines.push_back({"Its favourite: " + itemName(game, one.foods[0])});
        lines.push_back({""});
        if (const int best = bestFood(); best >= 0)
            lines.push_back({"Best for this spot: " + itemName(game, m_foods[static_cast<size_t>(best)].id), Tone::Gold});
        if (trapToSet(game))
        {
            if (m_bestTrap)
                lines.push_back({"Best trap: " + game.name(def(game, m_bestTrap))});
            m_keys.push_back({"(X)", "Set", "trap"});
        }
        else
            lines.push_back({"All your traps are out.", Tone::Dim});
    }
    void besideMine(const Game &game, const Insector &one, size_t row)
    {
        const uint32_t d = def(game, one.object), o = one.object;
        const bool adult = InsectronPage::adult(game, o), female = InsectronPage::female(game, o), team = inTeam(game, o);
        m_view.heading = "Cage " + std::to_string(one.cageNumber) + ", rank " + std::to_string(rank(game, d) + 1) +
                         (team ? ", in your team of " + std::to_string(m_team.size()) : "");
        m_view.parts = {insect(game, d, true, nameOf(game, o), game.name(d) + (adult ? ", adult" : ", larva") + (female ? ", female" : ", male"), Tone::Dim, colourOf(game, o))};
        auto &lines = m_view.lines;
        const Insector *other = m_compare >= 0 && static_cast<size_t>(m_compare) < m_mine.size() && static_cast<size_t>(m_compare) != row
                                    ? &m_mine[static_cast<size_t>(m_compare)]
                                    : nullptr;
        const auto part = [](int value, int most) { return static_cast<float>(value) / static_cast<float>(std::max(most, 1)); };
        const auto stat = [&](const char *word, uint32_t slot, int most) {
            const int value = number(game, o, slot);
            std::string text = std::string(word) + " " + std::to_string(value);
            Tone tone = Tone::Plain;
            if (other)
            {
                const int by = value - number(game, other->object, slot);
                text += by > 0 ? "  +" + std::to_string(by) : by < 0 ? "  " + std::to_string(by) : std::string("  same");
                tone = by > 0 ? Tone::Good : by < 0 ? Tone::Bad : Tone::Dim;
            }
            lines.push_back({text, tone, part(value, most)});
        };
        if (other)
            lines.push_back({"Against " + nameOf(game, other->object) + ":", Tone::Gold});
        const bool top = (game.ask(o, kMaxLevel) & 0xFFu) != 0u;
        lines.push_back({"Level " + std::to_string(number(game, o, kLevel)) + (top ? ", the highest" : ""), Tone::Plain,
                         top ? 1.0f : part(number(game, o, kExp), number(game, o, kNextExp))});
        stat("HP", kHpMost, 255);
        stat("Attack", kAttack, 127);
        stat("Defense", kDefense, 127);
        const int life = number(game, o, kLifeLeft), lifeMost = number(game, o, kLifeMost);
        lines.push_back({"Life " + std::to_string(life) + "/" + std::to_string(lifeMost), life > 0 ? Tone::Plain : Tone::Bad, part(life, lifeMost)});
        lines.push_back({"Fed", Tone::Plain, part(number(game, o, kSatiety), static_cast<int32_t>(game.word(kSatietyMost)))});
        if (const auto like = likes(game, d); like[0])
            lines.push_back({"Favourite food: " + itemName(game, like[0]), Tone::Gold});
        m_keys = {{"(X)", "Choose"}, {"(#)", "Match", m_compare >= 0 ? "off" : ""}, {"(A)", "Let go"}};
    }
    void besideFood(const Game &game, size_t row)
    {
        m_view.heading = m_choosing == kForTrap ? std::string("Food for the trap")
                                                : "Food for " + (m_target < m_mine.size() ? nameOf(game, m_mine[m_target].object) : std::string());
        if (row >= m_foods.size())
            return;
        m_keys = {{"(X)", m_choosing == kForTrap ? "Put in" : "Feed"}};
        const uint32_t d = game.definition(m_foods[row].id);
        m_view.parts = {{game.icon(d), false, game.name(d), m_view.rows[row].note, m_view.rows[row].tone, -1.0f}};
        if (m_choosing == kForInsector)
        {
            raises(game, m_foods[row].stack);
            m_view.lines.push_back({"Food it loves makes it train better.", Tone::Dim});
        }
        else if (m_here.empty())
            m_view.lines.push_back({"Stand where Insectors live to see who comes to each food.", Tone::Dim});
        else
        {
            m_view.lines.push_back({"Who comes to it where you stand:", Tone::Dim});
            for (const auto &one : m_here)
            {
                const int c = chance(one, m_foods[row].id);
                m_view.lines.push_back({(known(one.id) ? itemName(game, one.id) : std::string("? ? ?")) + "  " + std::to_string(c) + "%",
                                        c >= 100 ? Tone::Good : c > 0 ? Tone::Plain : Tone::Dim, static_cast<float>(c) / 100.0f});
            }
        }
    }
    // What a food raises, from the table InsectApplyItem reads it in: the food's kind, then HP,
    // attack, defense, and experience at +0xC.
    void raises(const Game &game, uint32_t food)
    {
        const uint32_t catalog = effects(game);
        if (!catalog || !game.loaded(5))
            return;
        const int16_t kind = static_cast<int16_t>(game.call(0x003D45D0u, {food}));
        const uint32_t iterator = callScratch(game.ctx);
        game.call(0x00370170u, {iterator, catalog + 0x88u});
        for (int n = 0; n < 256; ++n)
        {
            const uint32_t entry = game.call(0x00370040u, {iterator});
            if (!entry)
                return;
            if (game.get<int16_t>(entry) != kind)
                continue;
            const std::pair<const char *, int> gains[] = {{"HP", game.get<int8_t>(entry + 2u)},
                                                          {"Attack", game.get<int8_t>(entry + 3u)},
                                                          {"Defense", game.get<int8_t>(entry + 4u)},
                                                          {"Experience", game.get<uint16_t>(entry + 0xCu)}};
            for (const auto &[word, by] : gains)
                if (by != 0)
                    m_view.lines.push_back({std::string(word) + (by > 0 ? " +" : " ") + std::to_string(by), by > 0 ? Tone::Good : Tone::Bad});
            return;
        }
    }
    static uint32_t effects(const Game &game) { return game.word(game.word(game.word(0x004838ECu) + 0x9Cu) + 0xCu); }

    static constexpr const char *kGuideNames[] = {"Catching", "Choosing the food", "Raising them", "Breeding and fighting"};
    void guide(size_t row)
    {
        static const std::vector<std::vector<GamePageLine>> kPages = {
            {{"1. Stand where you want to catch. This Place shows what lives there."},
             {"2. Set a trap from there: it takes the best food you have, and you place it."},
             {"3. Go on playing. Insectors come while you explore and fight."},
             {"4. A message tells you of a catch, and Insectron is marked New. Collect it from wherever you are."},
             {""},
             {"Each spot has its own Insectors: a few steps can change the list.", Tone::Gold}},
            {{"Each Insector has one favourite food, and two more it likes."},
             {"Its favourite is sure to bring it, if your trap can hold it.", Tone::Gold},
             {"Food it likes keeps its chance as it is. Any other food takes 30 off."},
             {"Nothing comes to an empty trap."},
             {"Some Insectors slip out of the simpler traps."}},
            {{"Feed them under Insectors. Each food raises something of its own."},
             {"Food they love makes them train better.", Tone::Gold},
             {"Feeding uses up life, and with none left they grow no more. Easy Insector Care keeps it full."},
             {"A larva grows up as it is fed."}},
            {{"A grown male and a grown female can be paired for a new kind."},
             {"Pairs shows what each two would make, the ones you never had first.", Tone::Gold},
             {"The next rank comes from the higher ranked of the two. A few pairs make a kind of their own."},
             {"Both parents leave, and their child keeps the best of them, a little less."},
             {"For the Insectron tournament, choose five under Insectors and put them in your team: they stand ready when you enter."}}};
        if (row < kPages.size())
        {
            m_view.heading = kGuideNames[row];
            m_view.lines = kPages[row];
        }
    }

    // --- What the buttons do.

    void choose(const Game &game, Choosing what)
    {
        m_choosing = what;
        m_view.row = 0;
        renew(game);
    }
    bool back(const Game &game) override
    {
        if (m_choosing == kNothing)
            return false;
        m_choosing = kNothing;
        m_view.row = static_cast<int>(m_target);
        renew(game);
        return true;
    }
    void press(const Game &game, const Buttons &pressed) override
    {
        const size_t row = static_cast<size_t>(m_view.row);
        if (m_choosing == kNothing && (pressed.l2 || pressed.r2))
        {
            using rg::insectron::logic::next;
            if (pressed.l2 && m_view.tab == kMineTab)
                m_sort = next(m_sort);
            else if (pressed.r2 && m_view.tab == kMineTab)
                m_show = next(m_show);
            else if (pressed.r2 && m_view.tab == kPairsTab)
            {
                m_pairShow = next(m_pairShow);
                m_partner = 0u;
            }
            else if (pressed.r2 && m_view.tab == kHereTab)
                m_hereShow = next(m_hereShow);
            else if (pressed.r2 && m_view.tab == kAllTab)
                m_allShow = next(m_allShow);
            else
                return;
            game.sound(kSoundMove);
            m_compare = -1;
            m_view.row = 0;
            renew(game);
            return;
        }
        if (m_choosing != kNothing)
        {
            if (pressed.cross && row < m_foods.size())
                giveFood(game, m_foods[row]);
            return;
        }
        if (m_view.tab == kTrapsTab && pressed.cross && row < m_traps.size())
        {
            game.sound(kSoundYes);
            const uint32_t trap = m_traps[row];
            m_target = row;
            if (caught(game, trap))
                ask("Caught: " + itemName(game, caught(game, trap)), {{"Collect it", kCollect}, {"Let it go", kAskLetGo}, {"Not now", kNo}});
            else if (placed(game, trap))
                ask(place(game, trap), {{"Leave it there", kNo}, {"Pick the trap up", kAskPickUp}});
            else if (food(game, trap))
                ask(game.name(def(game, trap)), {{"Set it up here", kPlace}, {"Throw its food away", kAskEmpty}, {"Not now", kNo}});
            else
                ask(game.name(def(game, trap)), {{"Choose its food", kFood}, {"Not now", kNo}});
        }
        else if (m_view.tab == kTrapsTab && pressed.triangle && caughtCount(game) > 1)
        {
            std::string names;
            for (const uint32_t trap : std::vector<uint32_t>(m_traps))
                if (const uint16_t in = caught(game, trap); in && collect(game, trap))
                    names += (names.empty() ? "" : " and ") + itemName(game, in);
            if (!names.empty())
            {
                game.sound(kSoundYes);
                say(names + " join your Insectors!");
            }
            renew(game);
        }
        else if (m_view.tab == kMineTab && pressed.triangle && row < m_mine.size())
        {
            game.sound(kSoundYes);
            m_target = row;
            ask("Let " + nameOf(game, m_mine[row].object) + " go for good?", {{"Keep it", kNo}, {"Let it go", kRelease}});
        }
        else if (m_view.tab == kHereTab && pressed.cross && row < m_here.size())
            setHere(game, false);
        else if (m_view.tab == kMineTab && row < m_mine.size() && pressed.cross)
        {
            game.sound(kSoundYes);
            m_target = row;
            const uint32_t one = m_mine[row].object;
            std::vector<std::pair<std::string, int>> answers = {{"Feed it", kFeed}, {inTeam(game, one) ? "Take it off your tournament team" : "Put it in your tournament team", kTeam}};
            if (adult(game, one))
                answers.push_back({"Find it a partner", kPartner});
            answers.push_back({"Not now", kNo});
            ask(nameOf(game, one), std::move(answers));
        }
        else if (m_view.tab == kPairsTab && row < m_pairs.size() && pressed.cross)
        {
            if (!pairItem(game))
            {
                refuse(game, "You need " + (m_pairItem ? itemName(game, m_pairItem) : std::string("an item")) + " to pair them.");
                return;
            }
            game.sound(kSoundYes);
            ask("Both leave for good, and their child comes. Pair " + nameOf(game, m_pairs[row].she.object) + " and " + nameOf(game, m_pairs[row].he.object) + "?",
                {{"Not now", kNo}, {"Pair them", kPair}});
        }
        else if (m_view.tab == kMineTab && row < m_mine.size() && pressed.square)
        {
            game.sound(kSoundYes);
            m_compare = m_compare >= 0 ? -1 : static_cast<int>(row);
            if (m_compare >= 0)
                say("Now look at another to compare them.", Tone::Gold);
            renew(game);
        }
    }
    void refuse(const Game &game, const std::string &why)
    {
        game.sound(kSoundNo);
        say(why, Tone::Bad);
    }
    void giveFood(const Game &game, const Food &with)
    {
        if (m_choosing == kForTrap)
        {
            if (m_target >= m_traps.size() || !(game.call(kSetFood, {m_traps[m_target], with.stack}) & 0xFFu))
            {
                refuse(game, "This food can't go in a trap.");
                return;
            }
            game.sound(kSoundYes);
            say(itemName(game, with.id) + " is in the trap.");
            back(game);
            return;
        }
        if (m_target >= m_mine.size())
            return;
        const Insector one = m_mine[m_target];
        // What each food does is part of the cages' own data: without it the food would be
        // gone for nothing.
        if (!game.loaded(5) || !effects(game))
        {
            say("One moment...", Tone::Dim);
            return;
        }
        static constexpr std::pair<const char *, uint32_t> kGains[] = {{"HP", kHpMost}, {"Attack", kAttack}, {"Defense", kDefense}, {"Experience", kExp}, {"Level", kLevel}};
        std::array<int, std::size(kGains)> before{};
        for (size_t i = 0; i < before.size(); ++i)
            before[i] = number(game, one.object, kGains[i].second);
        if (!(game.call(kApplyItem, {one.cage, with.stack, one.object, 0u}) & 0xFFu))
        {
            refuse(game, "It isn't hungry yet.");
            return;
        }
        game.sound(kSoundYes);
        std::string text = nameOf(game, one.object) + " ate it up!";
        for (size_t i = 0; i < before.size(); ++i)
            if (const int by = number(game, one.object, kGains[i].second) - before[i])
                text += std::string("  ") + kGains[i].first + (by > 0 ? " +" : " ") + std::to_string(by);
        say(text);
        renew(game);
    }
    // Straight from "This Place": a trap in the bag, the best food, and out to place it.
    void setHere(const Game &game, bool asked)
    {
        uint32_t trap = 0u;
        for (const uint32_t one : m_traps)
            if (!placed(game, one) && !caught(game, one) && (!trap || one == m_bestTrap))
                trap = one;
        const int best = bestFood();
        if (!trap)
            refuse(game, "All your traps are out.");
        else if (!food(game, trap) && best < 0)
            refuse(game, "You have no food that would bring one.");
        else if (mayPlace(game) && !asked)
        {
            game.sound(kSoundYes);
            const uint16_t with = food(game, trap) ? food(game, trap) : m_foods[static_cast<size_t>(best)].id;
            ask(game.name(def(game, trap)) + " with " + itemName(game, with) + "?", {{"Set it up here", kPlaceHere}, {"Not now", kNo}});
        }
        else if (asked)
        {
            if (!game.toBag(trap))
            {
                refuse(game, "The trap is in storage, and your bag is full.");
                return;
            }
            if (!food(game, trap))
                game.call(kSetFood, {trap, m_foods[static_cast<size_t>(best)].stack});
            placeTrap(game, trap);
        }
    }
    void changeTeam(const Game &game, uint32_t one)
    {
        const std::string name = nameOf(game, one);
        if (inTeam(game, one))
        {
            leavesTeam(game, one);
            say(name + " is off your team.", Tone::Plain);
            return;
        }
        // Whoever is gone from the cages makes room.
        gather(game);
        m_team.erase(std::remove_if(m_team.begin(), m_team.end(),
                                    [&](const auto &had) { return std::none_of(m_mine.begin(), m_mine.end(), [&](const Insector &i) { return member(game, i.object) == had; }); }),
                     m_team.end());
        if (m_team.size() >= rg::insectteam::kPlaces)
        {
            refuse(game, "Your team has its five. Take one off first.");
            return;
        }
        m_team.push_back(member(game, one));
        rg::insectteam::keep(m_team);
        const size_t left = rg::insectteam::kPlaces - m_team.size();
        say(name + " is in your team. " + (left ? std::to_string(left) + " more to go." : std::string("All five are chosen!")), Tone::Gold);
    }
    bool mayPlace(const Game &game)
    {
        // As the game asks before Setup.
        const uint32_t group = game.call(kLocationGroup, {game.party()});
        if (game.get<uint8_t>(game.word(game.data() + 0x20u) + 0x24Cu) & 1u)
            refuse(game, "Not right now.");
        else if (group == 1u || group == 10u || !(game.call(kStandsStill, {}) & 0xFFu))
            refuse(game, "A trap can't be set here.");
        else if (!game.call(kRoomForTrap, {}))
            refuse(game, "There is too much going on here for a trap.");
        else
            return true;
        return false;
    }
    void placeTrap(const Game &game, uint32_t trap)
    {
        // The game only finds one in the bag.
        const uint32_t grid = game.word(kGrid);
        if (!grid)
            return;
        if (!game.toBag(trap))
        {
            refuse(game, "The trap is in storage, and your bag is full.");
            return;
        }
        // Who comes, and when, is drawn now, for the food in it and the spot the party is on
        // (CageRecRollCatchesMaybe, as MenuItemGridCloseState calls it): never without it.
        if (food(game, trap))
        {
            if (!game.loaded(4))
            {
                say("One moment...", Tone::Dim);
                return;
            }
            game.call(kRollCatches, {game.data(), trap});
        }
        rg::insectcare::rememberPlace(game.rdram, game.ctx, game.runtime);
        game.sound(kSoundYes);
        game.put<uint32_t>(grid + kGridItem, game.id(def(game, trap)));
        game.put<int16_t>(grid + kGridPlacing, 1);
        leaveFor(Exit::Field);
        m_done = true;
    }
    // Into a cage, and the trap back in the bag, as the game does both at the trap.
    bool collect(const Game &game, uint32_t trap)
    {
        const uint32_t cage = freeCage(game);
        if (!cage)
        {
            refuse(game, "Your cages are full. Let one go first.");
            return false;
        }
        const uint16_t id = caught(game, trap);
        const std::string where = placed(game, trap) ? rg::insectcare::trapPlace(game.rdram, record(game, trap)) : std::string();
        game.call(kUnplace, {trap});
        if (!game.call(kTakeCatch, {cage, trap}))
            return false;
        had(id, where);
        return true;
    }
    void answered(const Game &game, int answer) override
    {
        if (answer == kRelease)
        {
            // As the cage's own menu does it (InsectCageMenuRemoveConfirm).
            if (m_target < m_mine.size())
            {
                const std::string name = nameOf(game, m_mine[m_target].object);
                leavesTeam(game, m_mine[m_target].object);
                game.call(kCageRemove, {m_mine[m_target].cage, m_mine[m_target].object, 1u});
                m_compare = -1;
                say(name + " is free again.", Tone::Plain);
            }
            return;
        }
        if (answer == kFeed)
        {
            choose(game, kForInsector);
            return;
        }
        if (answer == kTeam)
        {
            if (m_target < m_mine.size())
                changeTeam(game, m_mine[m_target].object);
            return;
        }
        if (answer == kPartner)
        {
            if (m_target < m_mine.size())
            {
                m_partner = m_mine[m_target].object;
                m_pairShow = rg::insectron::logic::Had::All;
                turn(game, kPairsTab);
            }
            return;
        }
        if (answer == kPair)
        {
            pairThem(game);
            return;
        }
        if (answer == kPlaceHere)
        {
            setHere(game, true);
            return;
        }
        if (answer == kNo || m_target >= m_traps.size())
            return;
        const uint32_t trap = m_traps[m_target];
        switch (answer)
        {
        case kCollect:
            if (const uint16_t id = caught(game, trap); collect(game, trap))
                say(itemName(game, id) + " joins your Insectors!");
            break;
        case kAskLetGo: ask("Let the Insector go?", {{"Keep it", kNo}, {"Let it go and take the trap", kPickUp}}); break;
        case kAskPickUp: ask("The food in it will be lost.", {{"Leave it there", kNo}, {"Pick it up", kPickUp}}); break;
        case kPickUp:
            if (!(game.call(kRecall, {trap}) & 0xFFu))
                game.call(kClearCatch, {trap}); // one caught, in a trap already in the bag
            say("The trap is back in your bag.");
            break;
        case kPlace:
            if (mayPlace(game))
                placeTrap(game, trap);
            break;
        case kFood: choose(game, kForTrap); break;
        case kAskEmpty: ask("The food will be gone.", {{"Keep it", kNo}, {"Throw it away", kEmpty}}); break;
        case kEmpty:
            game.call(kClearFood, {trap});
            say("The trap is empty.");
            break;
        default: break;
        }
    }
};

} // namespace

bool insectronNews(const Game &game)
{
    for (const uint32_t trap : game.gear(kCastTrap))
        if (game.get<int16_t>(game.word(trap + 0x18u) + 4u) > 0)
            return true;
    return false;
}

std::unique_ptr<Page> makeInsectronPage() { return std::make_unique<InsectronPage>(); }

} // namespace rg::menupages
