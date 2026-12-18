#include "factory_sixty.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

#include "game_call.h"
#include "overlay/overlay_manager.h"
#include "return_hook.h"
#include "scene_timing.h"

namespace rg::factory60
{
namespace
{

// The frame's steps, in the order the task table runs them: the floor
// (TaskStepFactory), the menus (TaskStepMenuFactory) and the camera
// (FACTORY.BIN FactoryCameraUpdate, reached through a tail jump, so hooked
// there). The draws follow, TaskDrawMenuFactory2 the first of the Factory's.
constexpr uint32_t kCameraUpdate = 0x005050C0u;
constexpr uint32_t kFloorStep = 0x00367960u;
constexpr uint32_t kMenuStep = 0x00204880u;
constexpr uint32_t kFirstDraw = 0x00204850u;
// FactoryProduceDrawFailFlash: the red flash of a production that cannot
// run, its level (+0x68) and direction (+0x6C) moved once a draw.
constexpr uint32_t kFailFlash = 0x004F5000u;
constexpr uint32_t kFlashLevel = 0x68u;

// ModelSetPos, ModelSetRot, ModelSetScale (the cursor's arrow and frame), and
// NodeSetTranslation, NodeSetRotation (a machine held or put down,
// FactoryPartObjStateFollow): each writes its vector and marks what hangs on
// it to be worked out again.
constexpr int kSets = 5;
constexpr uint32_t kModelSet[kSets] = {0x00151110u, 0x00151080u, 0x00150FF0u, 0x001866B0u, 0x00186620u};
constexpr uint32_t kModelField[kSets] = {0x180u, 0x190u, 0x1A0u, 0x24u, 0x0Cu};
constexpr bool isPos(int set) { return set == 0 || set == 3; }
constexpr bool isRot(int set) { return set == 1 || set == 4; }

// GetCurrentScene, its camera's id, ObjRecGetLiveObject(scene, id); the
// camera's point looked at and eye, the goals of both (the scene's camera
// step eases toward those every frame, so they go along), and
// CameraApplyLookAt, which makes its matrix from them.
constexpr uint32_t kScene = 0x001F5BE0u, kSceneCamera = 0x001C3BC0u, kSceneCameraId = 0x4344u;
constexpr uint32_t kCameraAt = 0x50u, kCameraVectors[4] = {kCameraAt, 0x60u, 0xE0u, 0xF0u};
constexpr uint32_t kCameraApply = 0x001773D0u;
// TaskDrawFactory. It places the cursor's arrow again (0x50B3FC), by the square
// the cursor is in: worked out from a place half way, that is another square
// for a frame, so the cursor is left as it is and the arrow's place smoothed.
constexpr uint32_t kFloorDraw = 0x00367930u;

// The menus' widget lists (from gp; FactoryMenuStep): nodes of the widget
// and, at +8, the next node. A widget's x and y, and its color.
constexpr int32_t kWidgetLists[4] = {-0x498C, -0x4988, -0x4984, -0x4980};
constexpr uint32_t kWidgetPlace = 0x14u, kWidgetColor = 0x30u;

// Past these a thing was put somewhere else rather than moved.
constexpr float kFarModel = 60.0f, kFarWidget = 220.0f, kFarCamera = 120.0f;

bool g_installed = false;
std::atomic<bool> g_wanted{true}; // the setting, from the menu's thread
bool g_on = false;                // this frame
bool g_trace = false;

PS2Runtime::RecompiledFunction g_cameraUpdate = nullptr, g_floorStep = nullptr, g_menuStep = nullptr,
                               g_firstDraw = nullptr, g_floorDraw = nullptr, g_failFlash = nullptr, g_modelSet[kSets] = {};

// Something moved by the last step: where it was, where the step left it, and
// what the memory holds now.
struct Moved
{
    uint32_t address = 0u;
    int count = 0;    // floats
    uint32_t model = 0u; // written through the game's own setter `set`
    int set = 0;
    std::array<float, 4> from{}, to{}, shown{};
};
std::vector<Moved> g_moved;
uint32_t g_camera = 0u; // has vectors in g_moved

// What this step may move, as it was before.
std::unordered_map<uint32_t, std::array<float, 3>> g_models[kSets];
std::unordered_map<uint32_t, std::array<float, 2>> g_places;
std::unordered_map<uint32_t, std::array<float, 4>> g_colors;
bool g_stepping = false; // the floor's step runs: its model moves count
bool g_begun = false;    // this logic frame's first step came, and not yet its last
bool g_shown = false;    // this frame's places are written
float g_scale = 1.0f;    // the scene's, during a whole step

bool inRam(uint32_t address, uint32_t size)
{
    return address != 0u && (address & 3u) == 0u && (address & 0x1FFFFFFFu) + size <= PS2_RAM_SIZE;
}

template <typename T>
T read(const uint8_t *rdram, uint32_t address)
{
    T value{};
    if (inRam(address, sizeof(T)))
        std::memcpy(&value, rdram + (address & 0x1FFFFFFFu), sizeof(T));
    return value;
}

void writeFloats(uint8_t *rdram, uint32_t address, const float *values, int count)
{
    if (inRam(address, sizeof(float) * static_cast<uint32_t>(count)))
        std::memcpy(rdram + (address & 0x1FFFFFFFu), values, sizeof(float) * static_cast<size_t>(count));
}

// Shows everything the last step moved at `weight` of the way (1: where the
// step left it).
void show(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime, float weight)
{
    bool camera = false;
    for (Moved &moved : g_moved)
    {
        const size_t bytes = sizeof(float) * static_cast<size_t>(moved.count);
        std::array<float, 4> now{};
        if (inRam(moved.address, static_cast<uint32_t>(bytes)))
            std::memcpy(now.data(), rdram + (moved.address & 0x1FFFFFFFu), bytes);
        // Not what was left there: the game moved it, or let it go, since.
        if (std::memcmp(now.data(), moved.shown.data(), bytes) != 0)
        {
            moved.count = 0;
            continue;
        }
        std::array<float, 4> next = moved.to;
        if (weight < 1.0f)
            for (int i = 0; i < moved.count; ++i)
                next[i] = moved.from[i] + (moved.to[i] - moved.from[i]) * weight;
        if (std::memcmp(next.data(), moved.shown.data(), bytes) == 0)
            continue;
        if (moved.model != 0u)
        {
            const uint32_t vector = rg::callScratch(ctx);
            const float value[4] = {next[0], next[1], next[2], 1.0f};
            writeFloats(rdram, vector, value, 4);
            rg::callGame(rdram, ctx, runtime, kModelSet[moved.set], {moved.model, vector});
        }
        else
        {
            writeFloats(rdram, moved.address, next.data(), moved.count);
        }
        moved.shown = next;
        camera = camera || (g_camera != 0u && moved.address - g_camera < 0x100u);
    }
    std::erase_if(g_moved, [](const Moved &moved) { return moved.count == 0; });
    if (camera)
        rg::callGame(rdram, ctx, runtime, kCameraApply, {g_camera});
}

void add(const uint8_t *rdram, uint32_t address, const float *from, int count, float far, uint32_t model = 0u,
         int set = 0)
{
    Moved moved;
    moved.address = address;
    moved.count = count;
    moved.model = model;
    moved.set = set;
    if (!inRam(address, sizeof(float) * static_cast<uint32_t>(count)))
        return;
    std::memcpy(moved.to.data(), rdram + (address & 0x1FFFFFFFu), sizeof(float) * static_cast<size_t>(count));
    bool same = true;
    for (int i = 0; i < count; ++i)
    {
        moved.from[i] = from[i];
        if (model != 0u && isRot(set))
        {
            // The short way round.
            constexpr float kTurn = 6.2831853f;
            moved.from[i] = moved.to[i] - std::remainder(moved.to[i] - from[i], kTurn);
        }
        const float by = std::fabs(moved.to[i] - moved.from[i]);
        if (!(by <= far))
            return; // also not a number
        same = same && by == 0.0f;
    }
    if (same)
        return;
    moved.shown = moved.to;
    g_moved.push_back(moved);
}

template <typename Visit>
void forWidgets(const uint8_t *rdram, const R5900Context *ctx, Visit visit)
{
    const uint32_t gp = getRegU32(ctx, 28);
    for (const int32_t list : kWidgetLists)
    {
        uint32_t node = read<uint32_t>(rdram, read<uint32_t>(rdram, gp + static_cast<uint32_t>(list)));
        for (int guard = 0; node != 0u && guard < 1000; ++guard)
        {
            const uint32_t widget = read<uint32_t>(rdram, node);
            if (widget == 0u)
                break;
            visit(widget);
            node = read<uint32_t>(rdram, node + 8u);
        }
    }
}

std::array<float, 3> g_cameraBefore[4];

// Before a logic frame's first step: everything where the game left it, and
// where that is.
void begin(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_begun)
        return;
    g_begun = true;
    rg::timing::settleLogicPhase();
    show(rdram, ctx, runtime, 1.0f);
    g_moved.clear();
    for (auto &models : g_models)
        models.clear();
    const uint32_t scene = rg::callGame(rdram, ctx, runtime, kScene, {});
    g_camera = rg::callGame(rdram, ctx, runtime, kSceneCamera, {scene, read<uint32_t>(rdram, scene + kSceneCameraId)});
    for (int i = 0; i < 4; ++i)
        g_cameraBefore[i] = read<std::array<float, 3>>(rdram, g_camera + kCameraVectors[i]);
}

// The arrow as the floor's draw places it again: the last two places.
struct Arrow
{
    uint32_t model = 0u;
    std::array<float, 3> from{}, to{};
};
Arrow g_arrow;

// After its last one: what moved, and how far.
void end(uint8_t *rdram, const R5900Context *ctx)
{
    g_begun = false;
    if (g_camera != 0u)
        for (int i = 0; i < 4; ++i)
            add(rdram, g_camera + kCameraVectors[i], g_cameraBefore[i].data(), 3, kFarCamera);
    const size_t fixed = g_moved.size();
    for (int set = 0; set < kSets; ++set)
        for (const auto &[model, from] : g_models[set])
            if (set != 0 || model != g_arrow.model) // smoothArrow's
            add(rdram, model + kModelField[set], from.data(), 3, isPos(set) ? kFarModel : 10.0f, model, set);
    const size_t models = g_moved.size() - fixed;
    forWidgets(rdram, ctx, [&](uint32_t widget) {
        if (const auto it = g_places.find(widget); it != g_places.end())
            add(rdram, widget + kWidgetPlace, it->second.data(), 2, kFarWidget);
        if (const auto it = g_colors.find(widget); it != g_colors.end())
            add(rdram, widget + kWidgetColor, it->second.data(), 4, 1.0e6f);
    });
    if (g_trace)
    {
        static int count = 0;
        if (++count % 15 == 0)
            std::printf("[factory] moved: camera %zu, models %zu of %zu, widgets %zu of %zu\n", fixed,
                        models, g_models[0].size() + g_models[1].size() + g_models[2].size() + g_models[3].size() + g_models[4].size(),
                        g_moved.size() - fixed - models, g_places.size());
    }
}

// A step is reached half a step after it was taken: the frame it is taken on
// shows halfway, the one after it the whole.
float shownShare()
{
    return std::min(0.5f + rg::timing::logicFraction(), 1.0f);
}

void showFrame(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    show(rdram, ctx, runtime, shownShare());
    if (g_trace && g_camera != 0u)
    {
        static float last[2] = {};
        const auto at = read<std::array<float, 3>>(rdram, g_camera + kCameraAt);
        if (at[0] != last[0] || at[2] != last[1])
            std::printf("[factory] camera at %.2f %.2f, by %.2f %.2f\n", at[0], at[2], at[0] - last[0], at[2] - last[1]);
        last[0] = at[0];
        last[1] = at[2];
    }
}

// All the steps are done: what this frame shows, once.
void finish(uint8_t *rdram, const R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_shown)
        return;
    g_shown = true;
    if (g_begun)
        end(rdram, ctx);
    showFrame(rdram, ctx, runtime);
}

enum Step : uint32_t
{
    Camera,
    Floor,
    Menus,
};

void afterStep(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime, uint32_t step)
{
    rg::timing::setSceneScale(rdram, ctx, g_scale);
    g_stepping = false;
    if (step == Camera)
        finish(rdram, ctx, runtime);
}

template <Step Which>
void stepHook(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    const PS2Runtime::RecompiledFunction original = Which == Camera ? g_cameraUpdate
                                                    : Which == Floor ? g_floorStep
                                                                     : g_menuStep;
    if (!g_on)
    {
        // At 30 from here on: nothing left on its way.
        if (!g_moved.empty())
        {
            show(rdram, ctx, runtime, 1.0f);
            g_moved.clear();
        }
        g_begun = false;
        original(rdram, ctx, runtime);
        return;
    }
    if (Which == Floor)
        g_shown = false;
    switch (rg::timing::logicFrame(rdram, ctx))
    {
    case rg::timing::LogicFrame::AsIs:
        original(rdram, ctx, runtime);
        return;
    case rg::timing::LogicFrame::Skip:
        if (Which == Camera)
            finish(rdram, ctx, runtime);
        // The host stands in for `jr ra`.
        ctx->pc = getRegU32(ctx, 31);
        return;
    case rg::timing::LogicFrame::WholeStep:
        break;
    }
    begin(rdram, ctx, runtime);
    if (Which == Floor)
        g_stepping = true;
    if (Which == Menus)
    {
        g_places.clear();
        g_colors.clear();
        forWidgets(rdram, ctx, [&](uint32_t widget) {
            g_places[widget] = read<std::array<float, 2>>(rdram, widget + kWidgetPlace);
            g_colors[widget] = read<std::array<float, 4>>(rdram, widget + kWidgetColor);
        });
    }
    g_scale = rg::timing::sceneScale(rdram, ctx);
    rg::timing::setSceneScale(rdram, ctx, 1.0f);
    rg::hooks::callThen(original, rdram, ctx, runtime, &afterStep, Which);
}

// For a frame without the camera's step.
void firstDraw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (g_on && rg::timing::logicFrame(rdram, ctx) != rg::timing::LogicFrame::AsIs)
        finish(rdram, ctx, runtime);
    g_firstDraw(rdram, ctx, runtime);
}

bool g_drawing = false;

void smoothArrow(uint8_t *rdram, const R5900Context *ctx)
{
    const uint32_t model = getRegU32(ctx, 4), vector = getRegU32(ctx, 5);
    std::array<float, 3> place = read<std::array<float, 3>>(rdram, vector);
    if (g_arrow.model != model)
        g_arrow = {model, place, place};
    if (rg::timing::logicFrame(rdram, ctx) != rg::timing::LogicFrame::Skip)
    {
        g_arrow.from = g_arrow.to;
        g_arrow.to = place;
        if (std::hypot(g_arrow.to[0] - g_arrow.from[0], g_arrow.to[2] - g_arrow.from[2]) > kFarModel)
            g_arrow.from = g_arrow.to;
    }
    const float weight = shownShare();
    for (size_t i = 0; i < 3u; ++i)
        place[i] = g_arrow.from[i] + (g_arrow.to[i] - g_arrow.from[i]) * weight;
    if (g_trace)
        std::printf("[factory] arrow %.2f %.2f %.2f\n", place[0], place[1], place[2]);
    writeFloats(rdram, vector, place.data(), 3);
}

void afterFloorDraw(uint8_t *, R5900Context *, PS2Runtime *, uint32_t)
{
    g_drawing = false;
}

void floorDraw(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    g_drawing = g_on && rg::timing::logicFrame(rdram, ctx) != rg::timing::LogicFrame::AsIs;
    rg::hooks::callThen(g_floorDraw, rdram, ctx, runtime, &afterFloorDraw, 0u);
}

template <int Set>
void modelSet(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (Set == 0 && g_drawing)
        smoothArrow(rdram, ctx);
    if (g_stepping)
    {
        const uint32_t model = getRegU32(ctx, 4);
        // The first move of the step holds where the model was.
        g_models[Set].try_emplace(model, read<std::array<float, 3>>(rdram, model + kModelField[Set]));
    }
    g_modelSet[Set](rdram, ctx, runtime);
}

uint32_t g_flash = 0u;
std::array<float, 2> g_flashBefore;

void afterFailFlash(uint8_t *rdram, R5900Context *, PS2Runtime *, uint32_t)
{
    writeFloats(rdram, g_flash + kFlashLevel, g_flashBefore.data(), 2);
}

void failFlash(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
{
    if (!g_on || rg::timing::logicFrame(rdram, ctx) != rg::timing::LogicFrame::Skip)
    {
        g_failFlash(rdram, ctx, runtime);
        return;
    }
    g_flash = getRegU32(ctx, 4);
    g_flashBefore = read<std::array<float, 2>>(rdram, g_flash + kFlashLevel);
    rg::hooks::callThen(g_failFlash, rdram, ctx, runtime, &afterFailFlash, 0u);
}

} // namespace

void setEnabled(bool on)
{
    g_wanted.store(on, std::memory_order_relaxed);
}

bool beginFrame()
{
    g_on = g_installed && g_wanted.load(std::memory_order_relaxed);
    return g_on;
}

void install(PS2Runtime &runtime)
{
    const char *thirty = std::getenv("RG_FACTORY_30");
    if (!rg::timing::sixtyFps() || !rg::timing::stepFix(rg::timing::StepFix::Factory) ||
        (thirty != nullptr && *thirty == '1'))
        return;
    g_trace = std::getenv("RG_FACTORY_LOG") != nullptr;
    using rg::timing::hookFunction;
    g_installed = hookFunction(runtime, kFloorStep, &stepHook<Floor>, g_floorStep) &&
                hookFunction(runtime, kMenuStep, &stepHook<Menus>, g_menuStep) &&
                hookFunction(runtime, kFirstDraw, &firstDraw, g_firstDraw) &&
                hookFunction(runtime, kFloorDraw, &floorDraw, g_floorDraw) &&
                hookFunction(runtime, kModelSet[0], &modelSet<0>, g_modelSet[0]) &&
                hookFunction(runtime, kModelSet[1], &modelSet<1>, g_modelSet[1]) &&
                hookFunction(runtime, kModelSet[2], &modelSet<2>, g_modelSet[2]) &&
                hookFunction(runtime, kModelSet[3], &modelSet<3>, g_modelSet[3]) &&
                hookFunction(runtime, kModelSet[4], &modelSet<4>, g_modelSet[4]) &&
                rg::overlay::hookFunction("factory", kCameraUpdate, &stepHook<Camera>, g_cameraUpdate) &&
                rg::overlay::hookFunction("factory", kFailFlash, &failFlash, g_failFlash);
    if (!g_installed)
        std::fprintf(stderr, "[rg] 60 fps: the Factory's hooks are missing, it stays at 30\n");
}

} // namespace rg::factory60
