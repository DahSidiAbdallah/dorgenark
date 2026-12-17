#include "landing_marker.h"
#include "field_pace.h"
#include "modern_controls.h"

#include "companion_talk.h"
#include "control_guide_logic.h"

#include <chrono>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>

#include <smmintrin.h>

#include "button_art.h"
#include "ps2_runtime.h"
#include "return_hook.h"
#include "scene_timing.h"
#include "square_minimap.h"
#include "lock_on.h"
#include "combo_routes.h"
#include "party_tactics.h"
#include "transporter_save.h"
#include "fast_travel.h"
#include "travel_window.h"

namespace rg::landingmarker
{
namespace
{

// PlayerControlUpdate gives the character it controls its speed each frame, from
// one of two places.
constexpr uint32_t kCharaSetSpeedScale = 0x00238230u;
constexpr uint32_t kFromPlayerControlA = 0x001FCD7Cu;
constexpr uint32_t kFromPlayerControlB = 0x001FCD90u;
constexpr uint32_t kTaskDrawStatus = 0x002058B0u;
constexpr uint32_t kDrawListAddTexLoad = 0x001418C0u;
constexpr uint32_t kTextStyleInitPreset = 0x0026C540u;
constexpr uint32_t kTextStyleSetRgba = 0x0026F280u;
constexpr uint32_t kFontDrawText = 0x0026CDC0u;
constexpr uint32_t kCollectMapMarkers = 0x003CC390u;
constexpr uint32_t kTexLoadOrder = 0x338u;
constexpr uint32_t kSysTextStyle = 0x004E7BA0u;
constexpr uint32_t kDrawContext = 0x004810A4u;
constexpr uint32_t kDrawView = 0xF20u;
constexpr uint32_t kViewMatrix = 0x1C0u;
constexpr uint32_t kViewOffsetX = 0x14u + 0x24u;
constexpr uint32_t kViewOffsetY = 0x14u + 0x28u;
constexpr uint32_t kViewSizeX = 0x14u + 0x14u;
constexpr uint32_t kViewSizeY = 0x14u + 0x18u;
constexpr uint32_t kGameMode = 0x004B51A0u;
constexpr uint32_t kModeField = 6u;
constexpr uint32_t kModeBattle = 7u;
// The game's data: +0x10 the block MinimapDrawEntry asks for its markers.
constexpr uint32_t kGameData = 0x004B8B30u;
constexpr uint32_t kGameDataState = 0x10u;
// The character: position, its state flags and the ground under it.
constexpr uint32_t kCharaX = 0x70u;
constexpr uint32_t kCharaY = 0x74u;
constexpr uint32_t kCharaZ = 0x78u;
constexpr uint32_t kCharaFlags = 0x3D8u;
constexpr uint32_t kCharaGroundY = 0x3ECu;
constexpr uint32_t kFlagOnGround = 0x1u;
constexpr uint32_t kFlagHasGround = 0x4u;
// Half a metre: below this it is about to land, or only stepping down.
constexpr float kLeastHeight = 10.0f;
constexpr float kUnitsPerMetre = 20.0f;
// Closer than this, the player has arrived.
constexpr float kArrivedMetres = 3.0f;
// An arrow's cell, to centre it on the point, and the room kept at the screen's edge.
constexpr int kHalfWidth = 8;
constexpr int kHeight = 18;
constexpr int kEdgeLeft = 16;
constexpr int kEdgeRight = 72;
constexpr int kEdgeY = 24;
// The markers asked for: MinimapDrawEntry leaves room for four, this for more.
constexpr int kMaxMarkers = 16;
constexpr uint32_t kMarkerBytes = 16u;
// The button guide: two layers (its shadow, then it) of up to five lines.
constexpr int kGuideLines = 14;
constexpr int kMaxDraws = kMaxMarkers + 5 + 2 * kGuideLines;
constexpr uint32_t kTextBytes = 64u;

PS2Runtime::RecompiledFunction g_setSpeedScale = nullptr;
PS2Runtime::RecompiledFunction g_drawStatus = nullptr;
std::atomic<bool> g_landing{true};
std::atomic<bool> g_objective{true};
// The control guide's two switches (control_guide_logic.h): exploring, and battle.
std::atomic<bool> g_fieldGuide{rg::controlguide::logic::kDefaultOn};
std::atomic<bool> g_battleGuide{rg::controlguide::logic::kDefaultOn};
uint32_t g_texts = 0u;
uint32_t g_markers = 0u;
uint32_t g_markerTypes = 0u;

struct Draw
{
    int x = 0;
    int y = 0;
    uint32_t r = 0u;
    uint32_t g = 0u;
    uint32_t b = 0u;
};

enum class Stage
{
    Idle,
    Collecting,
    TexLoad,
    Preset,
    Colour,
    Text,
    PresetAgain,
    Done,
};

// The game thread's alone: the leader, where the drawing has got to, what it
// draws, and what the task was entered with.
uint32_t g_leader = 0u;
Stage g_stage = Stage::Idle;
Draw g_draws[kMaxDraws];
int g_drawCount = 0;
int g_drawIndex = 0;
uint32_t g_returnTo = 0u;
__m128i g_arguments[4] = {};

template <typename T>
bool read(const uint8_t *rdram, uint32_t address, T &out)
{
    address &= 0x1FFFFFFFu;
    if (address == 0u || address + sizeof(T) > PS2_RAM_SIZE)
    {
        return false;
    }
    std::memcpy(&out, rdram + address, sizeof(T));
    return true;
}

void setRegister(R5900Context *ctx, int reg, uint32_t value)
{
    ctx->r[reg] = _mm_set_epi64x(0, static_cast<int64_t>(static_cast<int32_t>(value)));
}

// a0 the character.
void setSpeedScale(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const uint32_t from = getRegU32(ctx, 31);
    if (from == kFromPlayerControlA || from == kFromPlayerControlB)
    {
        g_leader = getRegU32(ctx, 4);
    }
    g_setSpeedScale(rdram, ctx, runtime);
}

struct View
{
    float m[16] = {};
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    float sizeX = 0.0f;
    float sizeY = 0.0f;
};

bool readView(const uint8_t *rdram, View &view)
{
    uint32_t context = 0u, data = 0u;
    return read(rdram, kDrawContext, context) && read(rdram, context + kDrawView, data) &&
           read(rdram, data + kViewMatrix, view.m) && read(rdram, data + kViewOffsetX, view.offsetX) &&
           read(rdram, data + kViewOffsetY, view.offsetY) && read(rdram, data + kViewSizeX, view.sizeX) &&
           read(rdram, data + kViewSizeY, view.sizeY);
}

// As ProjectToScreenOffset: false for a point behind the camera, with the place
// still given, mirrored to the side it lies on.
bool project(const View &view, float x, float y, float z, float &screenX, float &screenY)
{
    const float *m = view.m;
    const float w = m[3] * x + m[7] * y + m[11] * z + m[15];
    const float divide = std::fabs(w) < 0.001f ? 0.001f : std::fabs(w);
    screenX = (m[0] * x + m[4] * y + m[8] * z + m[12]) / divide - (view.offsetX - view.sizeX * 0.5f);
    screenY = (m[1] * x + m[5] * y + m[9] * z + m[13]) / divide - (view.offsetY - view.sizeY * 0.5f);
    return w > 0.0f;
}

void landingArrow(const uint8_t *rdram, const View &view)
{
    uint32_t mode = 0u, flags = 0u;
    float x = 0.0f, y = 0.0f, z = 0.0f, ground = 0.0f, screenX = 0.0f, screenY = 0.0f;
    if (g_landing.load(std::memory_order_relaxed) && read(rdram, kGameMode, mode) &&
        (mode == kModeField || mode == kModeBattle) && read(rdram, g_leader + kCharaFlags, flags) &&
        !(flags & kFlagOnGround) && (flags & kFlagHasGround) && read(rdram, g_leader + kCharaX, x) &&
        read(rdram, g_leader + kCharaY, y) && read(rdram, g_leader + kCharaZ, z) &&
        read(rdram, g_leader + kCharaGroundY, ground) && y - ground >= kLeastHeight &&
        project(view, x, ground, z, screenX, screenY))
    {
        Draw &draw = g_draws[g_drawCount];
        draw.x = static_cast<int>(screenX) - kHalfWidth;
        draw.y = static_cast<int>(screenY) - kHeight;
        draw.r = 0x60u;
        draw.g = 0xD0u;
        draw.b = 0xFFu;
        ++g_drawCount;
        // The first text is always the plain arrow.
    }
}

// The lock-on reticle: a ring in four quarters round the locked enemy, a warm red, in
// place of the game's spinning marker (lock_on.cpp hides it). On a new target it closes
// in from outside, so the eye is led to it. The quarters are special characters of our
// own (button_art.h's kPromptLock), drawn at the screen's own sharpness.
constexpr int kQuarter = 22;
constexpr float kReticleOpen = 26.0f;       // how far out each quarter starts
constexpr float kReticleCloseSeconds = 0.16f;
void lockReticle(uint8_t *rdram, const View &view)
{
    static int32_t shownId = -1;
    static std::chrono::steady_clock::time_point since;
    float at[3] = {}, screenX = 0.0f, screenY = 0.0f;
    const bool known = rg::lockon::reticle(at);
    const int32_t id = known ? rg::lockon::reticleId() : -1;
    const auto now = std::chrono::steady_clock::now();
    if (id != shownId)
    {
        shownId = id;
        since = now;
    }
    if (!known || !project(view, at[0], at[1], at[2], screenX, screenY) || g_drawCount + 4 >= kMaxDraws)
        return;
    const float left = 1.0f - std::min(1.0f, std::chrono::duration<float>(now - since).count() / kReticleCloseSeconds);
    const int out = static_cast<int>(std::lround(kReticleOpen * left * left));
    const int x = static_cast<int>(std::lround(screenX)), y = static_cast<int>(std::lround(screenY));
    for (int quarter = 0; quarter < 4; ++quarter)
    {
        Draw &draw = g_draws[g_drawCount];
        draw.x = (quarter & 1) != 0 ? x + out : x - kQuarter - out;
        draw.y = (quarter & 2) != 0 ? y + out : y - kQuarter - out;
        draw.r = draw.g = draw.b = 0x80u; // the art has its own red
        char text[kTextBytes] = {};
        std::snprintf(text, sizeof(text), "[lk%d]", quarter + 1);
        std::memcpy(rdram + ((g_texts + static_cast<uint32_t>(g_drawCount) * kTextBytes) & 0x1FFFFFFFu), text,
                    sizeof(text));
        ++g_drawCount;
    }
}

void objectiveArrows(uint8_t *rdram, const View &view, int count)
{
    float leaderX = 0.0f, leaderY = 0.0f, leaderZ = 0.0f;
    if (!read(rdram, g_leader + kCharaX, leaderX) || !read(rdram, g_leader + kCharaY, leaderY) ||
        !read(rdram, g_leader + kCharaZ, leaderZ))
    {
        return;
    }
    for (int index = 0; index < count && index < kMaxMarkers && g_drawCount < kMaxDraws; ++index)
    {
        float position[3] = {};
        if (!read(rdram, g_markers + static_cast<uint32_t>(index) * kMarkerBytes, position))
        {
            continue;
        }
        const float dx = position[0] - leaderX, dy = position[1] - leaderY, dz = position[2] - leaderZ;
        const float metres = std::sqrt(dx * dx + dy * dy + dz * dz) / kUnitsPerMetre;
        if (metres < kArrivedMetres)
        {
            continue;
        }
        float screenX = 0.0f, screenY = 0.0f;
        const bool front = project(view, position[0], position[1], position[2], screenX, screenY);
        const float centreX = view.sizeX * 0.5f;
        if (!front)
        {
            // Behind the camera: pushed off the bottom, on its own side.
            screenX = centreX - (screenX - centreX);
            screenY = view.sizeY * 2.0f;
        }
        // The arrow tells the floor, as the corner map's star does by its colour: up or down
        // to an objective on another floor, across toward one on this floor. The readout's
        // place on the screen (at the edge when off it) still shows which way it lies.
        static const bool floorLog = std::getenv("RG_FLOOR_LOG") != nullptr;
        if (floorLog)
        {
            static int every = 0;
            if (every++ % 30 == 0)
            {
                float low = 0.0f, high = 0.0f;
                rg::squareminimap::floorRange(low, high);
                std::fprintf(stderr, "[floor] objective y %.1f leader y %.1f range %.1f..%.1f star %d\n", position[1], leaderY, low,
                             high, rg::squareminimap::objectiveFloor());
            }
        }
        // The floor by the objective's height against the floor the corner map shows (its
        // range seen on every pass): the star alone, drawn only when the objective is near
        // enough for the map, left far objectives' arrows pointing sideways (Dah, 1271m away
        // on a tower, 25000 units above a floor of -1200..2000).
        // The game's own answer first (the map's block and floor check, made for far
        // objectives too); the height against the floor only when no map was drawn lately.
        bool floorKnown = false;
        int floor = rg::squareminimap::objectiveFloor(&floorKnown);
        if (!floorKnown)
        {
            floor = rg::squareminimap::floorOf(position[1], leaderY, floorKnown);
        }
        const char *arrow = floor > 0 ? "[ar-u]" : floor < 0 ? "[ar-d]" : screenX < centreX ? "[ar-l]" : "[ar-r]";
        const int x = static_cast<int>(screenX), y = static_cast<int>(screenY);
        Draw &draw = g_draws[g_drawCount];
        draw.x = std::min(std::max(x - kHalfWidth, kEdgeLeft), static_cast<int>(view.sizeX) - kEdgeRight);
        draw.y = std::min(std::max(y - kHeight, kEdgeY), static_cast<int>(view.sizeY) - kEdgeY);
        // Coloured as the corner map's star: yellow on its floor, blue on another.
        draw.r = floor == 0 ? 0xFFu : 0x20u;
        draw.g = floor == 0 ? 0xD0u : 0x80u;
        draw.b = floor == 0 ? 0x40u : 0xFFu;
        char text[kTextBytes] = {};
        std::snprintf(text, sizeof(text), "%s %dm", arrow, static_cast<int>(metres));
        std::memcpy(rdram + ((g_texts + static_cast<uint32_t>(g_drawCount) * kTextBytes) & 0x1FFFFFFFu), text,
                    sizeof(text));
        ++g_drawCount;
    }
}

// Until when "Saving" shows.
std::chrono::steady_clock::time_point g_savingUntil;
int g_savingTurn = 0;
// What shows there: "Saving", or a note's words.
char g_noteText[32] = "Saving";

bool saving()
{
    return std::chrono::steady_clock::now() < g_savingUntil;
}
constexpr int kSavingFromRight = 140;
constexpr int kSavingY = 24;
constexpr int kNoteLetter = 10; // a letter's width, at most
constexpr int kSavingShadow = 2;

void plainLandingText(uint8_t *rdram)
{
    char text[kTextBytes] = {};
    std::snprintf(text, sizeof(text), "[ar-d]");
    std::memcpy(rdram + (g_texts & 0x1FFFFFFFu), text, sizeof(text));
}

namespace guidelogic = rg::controlguide::logic;

guidelogic::Switches guideSwitches()
{
    return {g_fieldGuide.load(std::memory_order_relaxed), g_battleGuide.load(std::memory_order_relaxed)};
}

guidelogic::Mode guideMode(uint32_t mode)
{
    return mode == kModeField ? guidelogic::Mode::Field
                              : mode == kModeBattle ? guidelogic::Mode::Battle : guidelogic::Mode::Other;
}

// The button guide: what the buttons do here, in the corner, as the game writes its
// buttons in text ((X) Cross, (O) Circle, (#) Square, (A) Triangle, [r1] R1), so they
// show what the player's keyboard or controller calls them (button_glyphs.h).
constexpr const char *kFieldGuide[] = {"(X): Talk",   "(O): Jump", "[r2]: Sprint", "[l2]: Walk",
                                       "[rs]: Camera", "[r3]: Look", "[l3]: Switch", "[tri]: Map", "(A): Menu", "[sel]: Pause", "[r1]: Travel"};
constexpr const char *kBattleGuide[] = {"(X): Attack", "(#): Sub Weapon", "(O): Jump", "[r1]: Guard",
                                        "[r2]: Sprint", "(A): Battle Menu", "[ar-u]: Lock On", "[ar-l][ar-r]: Target",
                                        "[r1] (Hold): Orders"};
// While Guard is held: what each button orders, the order in force in yellow. The first four
// are in the Tactics menu's order.
constexpr const char *kOrderGuide[] = {"[ar-l]: Fight Separate", "[ar-r]: Same Target", "[ar-u]: Go All-Out",
                                       "[ar-d]: Step Back", "[r2]: Heal Up"};
constexpr int kGuideLine = 18;
constexpr int kGuideShadow = 2;
// From the right edge, at the top: the compass, the minimap and the party's bars are
// at the bottom.
constexpr int kFieldGuideFromRight = 110;
constexpr int kFieldGuideY = 28;
constexpr int kFieldGuideLines = static_cast<int>(std::size(kFieldGuide));
constexpr int kBattleGuideFromRight = 150;
constexpr int kBattleGuideY = 40;

// A line with an added button (Select, R3, the right stick) shows only when that button
// is drawn as a key or an Xbox pad's: the PlayStation's has no picture for it.
bool lineShown(const char *line)
{
    namespace art = rg::buttons::art;
    if (rg::companiontalk::talking())
    {
        return false;
    }
    // The combos' lines (combo_routes.h): mid-string, the stick toward or away from the
    // target with the attack, and a jump on the string's last hit.
    if (std::strstr(line, ": Dash In") || std::strstr(line, ": Finisher") || std::strstr(line, ": Launch"))
    {
        return rg::comboroutes::enabled();
    }
    // Their buttons are others in the game's own layout, and walking has none there.
    if (!rg::moderncontrols::enabled() && (std::strstr(line, ": Map") || std::strstr(line, ": Pause")))
    {
        return false;
    }
    if (!rg::fieldpace::sprintEnabled() && (std::strstr(line, ": Sprint") || std::strstr(line, ": Walk")))
    {
        return false;
    }
    if (std::strstr(line, ": Orders"))
    {
        return rg::partytactics::canOrder();
    }
    if (std::strncmp(line, "[sel]", 5) == 0)
    {
        return art::promptDrawn(art::kPromptSelect);
    }
    if (std::strncmp(line, "[r3]", 4) == 0)
    {
        return art::promptDrawn(art::kPromptR3);
    }
    if (std::strncmp(line, "[l3]", 4) == 0)
    {
        return art::promptDrawn(art::kPromptL3);
    }
    if (std::strncmp(line, "[r1]: Travel", 12) == 0)
    {
        return rg::transportersave::galaxyMapHere();
    }
    if (std::strncmp(line, "[tri]", 5) == 0)
    {
        return art::promptDrawn(art::kPromptTriangle);
    }
    if (std::strncmp(line, "[rs]", 4) == 0)
    {
        return art::promptDrawn(art::kPromptRightStick);
    }
    return true;
}

void guide(uint8_t *rdram, const View &view, uint32_t mode)
{
    // Each mode's own switch; not over the full map: none of the field's buttons act there,
    // and the picker writes its own.
    const guidelogic::Switches on = guideSwitches();
    const guidelogic::Mode in = guideMode(mode);
    // The map is asked about only when the field's guide would show, as before.
    const bool mapOpen =
        in == guidelogic::Mode::Field && guidelogic::shown(on, in, false) && rg::fasttravel::list().mapOpen;
    if (!guidelogic::shown(on, in, mapOpen))
    {
        return;
    }
    const bool battle = mode == kModeBattle;
    const bool ordering = battle && rg::partytactics::ordering();
    const char *const *lines = ordering ? kOrderGuide : battle ? kBattleGuide : kFieldGuide;
    const int count =
        static_cast<int>(ordering ? std::size(kOrderGuide) : battle ? std::size(kBattleGuide) : std::size(kFieldGuide));
    const int inForce = ordering ? rg::partytactics::order(rdram) : -1;
    const int healLine = static_cast<int>(std::size(kOrderGuide)) - 1;
    const int x = static_cast<int>(view.sizeX) - (battle ? kBattleGuideFromRight : kFieldGuideFromRight);
    const int top = battle ? kBattleGuideY : kFieldGuideY;
    for (const int layer : {0, 1})
    {
        int row = 0;
        for (int line = 0; line < count && g_drawCount < kMaxDraws; ++line)
        {
            if (!lineShown(lines[line]))
            {
                continue;
            }
            Draw &draw = g_draws[g_drawCount];
            const int shadow = layer == 0 ? kGuideShadow : 0;
            const uint8_t shade = layer == 0 ? 0x00u : 0xFFu;
            draw.x = x + shadow;
            draw.y = top + row++ * kGuideLine + shadow;
            draw.r = shade;
            const bool lit = layer == 1 && ordering &&
                             (line == inForce || (line == healLine && rg::partytactics::healingUp()));
            draw.g = lit ? uint8_t(0xD0u) : shade;
            draw.b = lit ? uint8_t(0x40u) : shade;
            char text[kTextBytes] = {};
            std::snprintf(text, sizeof(text), "%s", lines[line]);
            std::memcpy(rdram + ((g_texts + static_cast<uint32_t>(g_drawCount) * kTextBytes) & 0x1FFFFFFFu), text,
                        sizeof(text));
            ++g_drawCount;
        }
    }
}

// Away from the field the minimap's task may not run: the window is let go here.
void closeTravelWindow(uint8_t *rdram)
{
    uint32_t mode = 0u;
    if (!rg::fasttravel::list().open || !read(rdram, kGameMode, mode) || mode != kModeField)
    {
        rg::travelwindow::close(rdram);
    }
}

// The fast travel's picker and the quarries' line, while the full map is open: the game's
// own window, drawn after the map (MinimapDraw), whose dark sheet covers the whole frame. So
// the map keeps its full height and the window stands on it, as bright as the map.
constexpr uint32_t kMinimapDraw = 0x001FFBC0u;
PS2Runtime::RecompiledFunction g_minimapDraw = nullptr;

void travelWindow(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    uint32_t mode = 0u;
    const rg::fasttravel::List list = rg::fasttravel::list();
    if (list.open && read(rdram, kGameMode, mode) && mode == kModeField)
    {
        rg::travelwindow::draw(rdram, ctx, runtime, list);
    }
    else
    {
        rg::travelwindow::close(rdram);
    }
    if (list.mapOpen && read(rdram, kGameMode, mode) && mode == kModeField)
    {
        rg::travelwindow::drawBounties(rdram, ctx, runtime, list.bounties, list.open);
    }
}

void afterMinimap(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t)
{
    travelWindow(rdram, ctx, runtime);
}

void minimapDraw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    rg::hooks::callThen(g_minimapDraw, rdram, ctx, runtime, &afterMinimap, 0u);
}

void drawStatus(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    View view;
    if (g_stage == Stage::Idle)
    {
        uint32_t mode = 0u, state = 0u;
        const bool wanted = g_texts != 0u && g_leader != 0u && read(rdram, kGameMode, mode) &&
                            (mode == kModeField || mode == kModeBattle) &&
                            (g_landing.load(std::memory_order_relaxed) || saving() ||
                             guidelogic::shown(guideSwitches(), guideMode(mode), false) || (mode == kModeBattle && rg::lockon::reticleShown()) ||
                             (mode == kModeField && g_objective.load(std::memory_order_relaxed)));
        if (!wanted || !readView(rdram, view))
        {
            g_drawStatus(rdram, ctx, runtime);
            closeTravelWindow(rdram);
            return;
        }
        g_returnTo = getRegU32(ctx, 31);
        std::memcpy(g_arguments, &ctx->r[4], sizeof(g_arguments));
        setRegister(ctx, 31, kTaskDrawStatus);
        g_drawCount = 0;
        g_drawIndex = 0;
        landingArrow(rdram, view);
        if (g_drawCount > 0)
        {
            plainLandingText(rdram);
        }
        if (mode == kModeBattle)
        {
            lockReticle(rdram, view);
        }
        if (mode == kModeField && g_objective.load(std::memory_order_relaxed) && !rg::companiontalk::talking() &&
            read(rdram, kGameData + kGameDataState, state) && state != 0u)
        {
            g_stage = Stage::Collecting;
            setRegister(ctx, 4, state);
            setRegister(ctx, 5, g_markers);
            setRegister(ctx, 6, g_markerTypes);
            ctx->pc = kCollectMapMarkers;
            return;
        }
        g_stage = Stage::TexLoad;
    }
    else if (g_stage == Stage::Collecting)
    {
        const int count = static_cast<int>(getRegU32(ctx, 2));
        if (readView(rdram, view))
        {
            objectiveArrows(rdram, view, count);
        }
        g_stage = Stage::TexLoad;
    }
    if (g_stage == Stage::TexLoad && saving() && g_drawCount + 1 < kMaxDraws && readView(rdram, view))
    {
        // The arrow turns, as a save icon does.
        ++g_savingTurn;
        constexpr const char *kTurns[] = {"[ar-u]", "[ar-r]", "[ar-d]", "[ar-l]"};
        char text[kTextBytes] = {};
        std::snprintf(text, sizeof(text), "%s %s", kTurns[(g_savingTurn / 8) % 4], g_noteText);
        uint32_t savingMode = 0u;
        const bool underGuide =
            read(rdram, kGameMode, savingMode) && guidelogic::noteUnderGuide(guideSwitches(), guideMode(savingMode));
        for (const int layer : {0, 1})
        {
            Draw &draw = g_draws[g_drawCount];
            const int shadow = layer == 0 ? kSavingShadow : 0;
            const uint8_t shade = layer == 0 ? 0x00u : 0xFFu;
            // Under the button guide when it shows, lined up with it; further in when the
            // words would run off the edge.
            const int wide = (static_cast<int>(std::strlen(g_noteText)) + 3) * kNoteLetter;
            draw.x = static_cast<int>(view.sizeX) -
                     std::max(underGuide ? kFieldGuideFromRight : kSavingFromRight, wide) + shadow;
            draw.y = (underGuide ? kFieldGuideY + kFieldGuideLines * kGuideLine + kGuideLine / 2 : kSavingY) + shadow;
            draw.r = shade;
            draw.g = shade;
            draw.b = shade;
            std::memcpy(rdram + ((g_texts + static_cast<uint32_t>(g_drawCount) * kTextBytes) & 0x1FFFFFFFu), text,
                        sizeof(text));
            ++g_drawCount;
        }
    }
    if (g_stage == Stage::TexLoad && readView(rdram, view))
    {
        uint32_t mode = 0u;
        if (read(rdram, kGameMode, mode) && (mode == kModeField || mode == kModeBattle))
        {
            guide(rdram, view, mode);
        }
    }
    if (g_stage == Stage::TexLoad && g_drawCount == 0)
    {
        g_stage = Stage::Done;
    }
    switch (g_stage)
    {
    case Stage::TexLoad: {
        uint32_t context = 0u;
        read(rdram, kDrawContext, context);
        setRegister(ctx, 4, context);
        setRegister(ctx, 5, kTexLoadOrder);
        ctx->f[12] = 1.0f;
        ctx->pc = kDrawListAddTexLoad;
        g_stage = Stage::Preset;
        return;
    }
    case Stage::Preset:
        setRegister(ctx, 4, kSysTextStyle);
        setRegister(ctx, 5, 1u);
        ctx->pc = kTextStyleInitPreset;
        g_stage = Stage::Colour;
        return;
    case Stage::Colour: {
        const Draw &draw = g_draws[g_drawIndex];
        setRegister(ctx, 4, kSysTextStyle);
        setRegister(ctx, 5, draw.r);
        setRegister(ctx, 6, draw.g);
        setRegister(ctx, 7, draw.b);
        setRegister(ctx, 8, 0x80u);
        ctx->pc = kTextStyleSetRgba;
        g_stage = Stage::Text;
        return;
    }
    case Stage::Text: {
        const Draw &draw = g_draws[g_drawIndex];
        setRegister(ctx, 4, kSysTextStyle);
        setRegister(ctx, 5, g_texts + static_cast<uint32_t>(g_drawIndex) * kTextBytes);
        setRegister(ctx, 6, static_cast<uint32_t>(draw.x));
        setRegister(ctx, 7, static_cast<uint32_t>(draw.y));
        ctx->pc = kFontDrawText;
        ++g_drawIndex;
        g_stage = g_drawIndex < g_drawCount ? Stage::Colour : Stage::PresetAgain;
        return;
    }
    case Stage::PresetAgain:
        setRegister(ctx, 4, kSysTextStyle);
        setRegister(ctx, 5, 1u);
        ctx->pc = kTextStyleInitPreset;
        g_stage = Stage::Done;
        return;
    default:
        // All drawn: the task as it was entered.
        g_stage = Stage::Idle;
        std::memcpy(&ctx->r[4], g_arguments, sizeof(g_arguments));
        setRegister(ctx, 31, g_returnTo);
        g_drawStatus(rdram, ctx, runtime);
        closeTravelWindow(rdram);
        return;
    }
}

} // namespace

void install(PS2Runtime &runtime)
{
    g_texts = runtime.guestCalloc(kMaxDraws, kTextBytes);
    g_markers = runtime.guestCalloc(kMaxMarkers, kMarkerBytes);
    g_markerTypes = runtime.guestCalloc(kMaxMarkers, sizeof(int16_t));
    if (const char *value = std::getenv("RG_LANDING_MARKER"))
    {
        g_landing.store(*value != '0', std::memory_order_relaxed);
    }
    if (const char *value = std::getenv("RG_BUTTON_GUIDE"))
    {
        setGuideEnabled(*value != '0');
    }
    if (const char *value = std::getenv("RG_OBJECTIVE_MARKER"))
    {
        g_objective.store(*value != '0', std::memory_order_relaxed);
    }
    if (g_texts == 0u || g_markers == 0u || g_markerTypes == 0u ||
        !rg::timing::hookFunction(runtime, kCharaSetSpeedScale, &setSpeedScale, g_setSpeedScale) ||
        !rg::timing::hookFunction(runtime, kMinimapDraw, &minimapDraw, g_minimapDraw) ||
        !rg::timing::hookFunction(runtime, kTaskDrawStatus, &drawStatus, g_drawStatus))
    {
        std::fprintf(stderr, "[rg] no landing or objective markers\n");
    }
}

void showNote(const char *text, float seconds)
{
    std::snprintf(g_noteText, sizeof(g_noteText), "%s", text);
    g_savingUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int>(seconds * 1000.0f));
}

void showSaving(float seconds)
{
    std::snprintf(g_noteText, sizeof(g_noteText), "Saving");
    g_savingUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<int>(seconds * 1000.0f));
}

void setEnabled(bool on)
{
    g_landing.store(on, std::memory_order_relaxed);
}

void setObjectiveEnabled(bool on)
{
    g_objective.store(on, std::memory_order_relaxed);
}

void setGuideEnabled(bool on)
{
    setFieldGuideEnabled(on);
    setBattleGuideEnabled(on);
}

void setFieldGuideEnabled(bool on)
{
    g_fieldGuide.store(on, std::memory_order_relaxed);
}

void setBattleGuideEnabled(bool on)
{
    g_battleGuide.store(on, std::memory_order_relaxed);
}

} // namespace rg::landingmarker
