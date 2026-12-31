#pragma once

// The native pipeline (Rogue Galaxy: added; the game's docs/NATIVE-PIPELINE.md).
//
// Producers push records (native_records.h) from any thread, in the order
// the game built them; the renderer drains them on the thread that owns the
// GPU device. So far (step 3a of the plan) the renderer keeps the targets,
// cameras, textures and palettes it is sent, counts how ready the draws are
// for the features (R1-R5), and presents its scene target with the mesh
// draws of the last frame a Present record closed (step 4b). Nothing of the
// GS here.

#include "gfx/prepared_store.h"
#include "gfx/native/native_records.h"
#include "gfx/native/carried_logic.h"
#include "gfx/native/grass_logic.h"
#include "gfx/native/living_logic.h"
#include "gfx/native/material_logic.h"
#include "gfx/native/place_logic.h"
#include "gfx/native/round_logic.h"

#include <atomic>
#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace dq8::gfx::native
{
// The switch: the game's native renderer flag, which the game provides as
// `outer`; RG_NATIVE_PIPELINE=0 keeps the pipeline off under it. Decided
// once, at the first enabled() call after setOuterSwitch (the game's
// settings read by then); false until then.
void setOuterSwitch(bool (*outer)());
bool enabled();

// Vertices moved by the GPU (MeshDraw::palette, sphere): asked for before the
// renderer has its device, and ready once it has made what they take, a
// pipeline of each kind included. Never ready on a GPU that refuses one: the
// producer moves them itself. Any thread.
void askMoved();
bool movedAsked();
bool movedReady();

// Any thread. Dropped when the pipeline is off.
void push(Record &&record);
// A mesh draw, moved straight into the queue. Under the same lock the
// pushing thread takes storage for its next draw (takeStorage), if the
// renderer has handed any back.
void push(MeshDraw &&draw);
// A new MeshDraw's vertex and index storage, empty, for the counts it will
// hold: from a draw the renderer is done with when this thread has one of
// the size, else allocated. Allocated on the producer's thread and freed on
// the renderer's, each draw's two vectors cost both threads (most on the
// Steam Deck, whose allocator locks the producer's arena for the free).
// Leaves a vector that already has storage as it is. Any thread.
void takeStorage(std::vector<Vertex> &vertices, std::vector<uint32_t> &indices, size_t vertexCount,
                 size_t indexCount);
// A draw's storage from takeStorage, for a draw that is not pushed after
// all: kept for this thread's next draws, as push would have. Any thread.
void giveBack(std::vector<Vertex> &vertices, std::vector<uint32_t> &indices);

// The host pixels a game pixel of the last frame drawn, 1 before any: for a
// producer whose art depends on it. Any thread.
uint32_t renderScale();

// The formats the GPU samples, a bit each (1 << PixelFormat); 0 until the
// renderer has its device. Any thread.
uint32_t sampledFormats();

// Textures the renderer let go of (its memory budget): a producer that sends
// a texture once and names it by id afterwards drains these and sends them
// again when next used. Any thread.
std::vector<Id> takeEvicted();

// The larger pictures' budget (Texture::scale), the GS backend's. Those drawn
// in the last second are kept past it, so a producer holds new ones back
// from kLargerMost on: their draws have the game's textures.
constexpr uint64_t kLargerBudget = 512ull << 20;
constexpr uint64_t kLargerMost = 640ull << 20;

// Step 7b: depth reads (the game's lens flare tests the sun against the
// scene's depth), answered a frame or two late, without waiting for the GPU.
// The caller asks and takes the last answer for a read in its place: reads
// are told apart by their order since the renderer last took them, and an
// answer is used only for a block of the same target and size. The
// renderer, at each frame it draws, publishes the blocks it copied out of
// its depth for the reads before, and copies out what was asked since.
struct DepthBlock
{
    Id target = 0; // a depth target
    int32_t x = 0, y = 0;
    uint32_t width = 0, height = 0; // in the game's pixels
};
constexpr uint32_t kMaxDepthReads = 4u; // a frame's
constexpr uint32_t kMaxDepthSide = 64u;
// Any thread: the block's depth, reversed (1 nearest, 0 the clear), one
// value a game pixel (the nearest of the pixels it covers), rows in order.
// False when there is no answer for it yet.
bool readDepth(const DepthBlock &block, std::vector<float> &out);

// Step 7c: the game's colour reads (the fade's and the menu's frame
// captures), from what the renderer drew last, or the game has drawn so far
// (`open`), each game pixel the mean of the pixels it covers. The caller opens a read and waits; the renderer's
// owner's presenting thread, which runs beside the game's (step 7d), sees
// colorReadsWaiting and calls Renderer::serveColorReads.
struct ColorRead
{
    Id target = 0;
    Rect rect; // in the target's game pixels
    // With the draws of the frame still open, all pushed before the read:
    // the menu's picture is the scene before the map and the HUD.
    bool open = false;
};
uint32_t beginColorRead(const ColorRead &read);
// Any thread: a read was opened and not answered yet.
bool colorReadsWaiting();
// RGBA8, rows in order, alpha as the game's (0x80 is 1.0). False when the
// renderer could not serve it, or did not within `timeoutMs`.
bool waitColorRead(uint32_t id, std::vector<uint8_t> &rgba, uint32_t timeoutMs);

// A line of the producers' own counts, printed with the renderer's.
void setProducerStats(std::function<std::string()> line);

// Where the 3D scene ends in a frame (the game's marker, kSceneEnd), for the
// owner's finishing passes over it: shading, smooth edges, sharpening.
// Whether the producers keep what faces away from the camera (MeshDraw::away),
// for the sun's shadows (Rogue Galaxy: added).
inline std::atomic<bool> g_keepAway{false};
// "rounder_shapes" as the frames are drawn, 0 off (round_logic.h; Rogue Galaxy: added): with it the
// producers leave people at the picture's edge whole, for the GPU to cut.
inline std::atomic<int> g_rounder{0};

// Where the sun looks from: a map of depths along its way, in two boxes side
// by side in one texture, a fine one near the camera and a wide one.
struct SunView
{
    static constexpr uint32_t kSize = 2048; // of each box's map, a side
    float across[3] = {}, down[3] = {};     // the map's axes in the world
    float along[4] = {};                    // a place's depth, 0-1: xyz . place + w
    float boxes[2][4] = {};                 // centre by the axes, 1 / half its width
};

// The level of water whose mirror is drawn (mirror_logic.h).
struct MirrorView
{
    float level = 0.0f;
    float box[4] = {};     // what it can take of the picture, in game pixels
    float sunShare = 1.0f; // as SdlGpuSceneView's
};

inline constexpr float kSceneEnd[3] = {91.0f, 51.0f, 199.0f};
struct SceneEnd
{
    SDL_GPUCommandBuffer *commands = nullptr;
    SDL_GPUTexture *color = nullptr; // what is finished, in place
    SDL_GPUTexture *copy = nullptr;  // the same picture, to read
    SDL_GPUTexture *depth = nullptr; // readable by a shader
    uint32_t width = 0, height = 0;  // the textures', in host pixels
    uint32_t scale = 1;
    Rect area; // the scene's, in game pixels
    // The game's window depth of a depth d here: depthBase + depthRange * d.
    float depthBase = 0.0f, depthRange = 1.0f;
    float view[16] = {};           // the scene's world to view, row vectors; all 0: unknown
    SDL_GPUTexture *sun = nullptr; // the depths the sun sees, with sunView; none: no sun
    SunView sunView;
    SDL_GPUTexture *shine = nullptr; // how much each pixel mirrors, the color's size; none: nothing does
    // What each pixel's own triangle is (surface_logic.h), the color's size; none: the
    // finishing takes its normals from the depth, as before.
    SDL_GPUTexture *surface = nullptr;
    // What Surface Detail makes of each pixel (detail_logic.h), beside it; none: it is off.
    SDL_GPUTexture *detail = nullptr;
    // The scene as the water throws it back, over the same area at its own size, its alpha how much
    // it covers; none: no water seen, or effects_water_mirror = 0.
    SDL_GPUTexture *mirror = nullptr;
    float mirrorLevel = 0.0f;
    // What lies highest over each spot about the leader (place_logic.h RoofMap); none: not known.
    SDL_GPUTexture *roofs = nullptr;
    float roofCentre[2] = {};
    // The game's fog colour this frame (0..1), from the surface pass's fogged draws when they all
    // agree (plan step 3); not known: the effects leave fog as before.
    bool fogKnown = false;
    float fogColour[3] = {0.0f, 0.0f, 0.0f};
};

// The player's picture options, as the owner has them for this frame.
struct Look
{
    bool maps = false; // the marked maps in their redrawn look (gs_draw.frag's mapRelief)
    // The corner map's floor badge: the floor (0 none) and its radius.
    float badgeFloor = 0.0f, badgeRadius = 0.0f;
    bool smoothTextures = false; // every texture of the scene filtered, whatever the game asks
    uint32_t anisotropicTaps = 0;
    bool mipmaps = false; // smaller copies of the textures for what is far (mip_logic.h)
    bool shine = false; // the finishing wants to know what mirrors
    bool surface = false; // and what each pixel's triangle is (effects_surface_pass)
    int detail = 0;       // Surface Detail, with `surface` (detail_logic.h)
    bool birds = false, life = false; // birds; what else flies and drifts (life_logic.h)
    float lifeMany = 1.0f; // times how many
    float sparks[4][4] = {}; // the fires sparks rise from: where; how many
    int sparkFires = 0;
    // The living world (living_logic.h), 0 off to 4: which block of the map, what hour it is there,
    // the party's feet, what burns near by, the water, and the wisps.
    int living = 0, block = -1;
    logic::Hour hour;
    float feet[3] = {};
    std::vector<logic::Glow> glows;
    std::vector<logic::Pool> pools;
    std::vector<logic::Wisp> wisps;
    int rounder = 0;      // Rounder Shapes, 0 off to 4 Ultra (round_logic.h)
    int grass = 0;        // with `surface`: 1 few to 4 thick and far (grass_logic.h); any: leaves sway
    std::function<void(const SceneEnd &)> finishScene; // none: nothing to finish
    // Fills where the sun looks from, given the scene's world to view; false: no sun.
    std::function<bool(const float view[16], SunView &)> sunView;
    // Fills which water shows; false: none does. Empty: no mirror.
    std::function<bool(const float view[16], MirrorView &)> mirrorView;
};

// The readiness counters, docs/NATIVE-PIPELINE.md's R1-R5, over the mesh
// draws drained.
struct Readiness
{
    uint64_t meshDraws = 0;
    uint64_t cameraAndModel = 0; // R1
    uint64_t objectIdentity = 0; // R2
    uint64_t sceneFloatDepth = 0; // R3
    uint64_t materialKnown = 0;  // R4
    uint64_t normals = 0;        // R5
};

class Renderer
{
public:
    // Whether this device can run the pipeline, asked once before the game
    // starts, while the GS can still be chosen: makes the shaders and a
    // pipeline of each kind every scene needs, and keeps them for the first
    // frame. False with `error` set, nothing kept, when the GPU refuses one.
    // DQ8_GFX_NO_NATIVE_PIPELINE=1 answers false, to try that path.
    bool usable(SDL_GPUDevice *device, std::string &error);
    // Step 7c: answers every colour read waiting, from the targets as the
    // last frame drawn left them, or as the open frame's draws do
    // (ColorRead::open); waits for the GPU. Anything the owner has
    // pending must be submitted first.
    void serveColorReads(SDL_GPUDevice *device);
    // Before render and serveColorReads, on their thread.
    void setLook(Look look) { m_look = std::move(look); }
    // The triggered dump's colour targets, as PPM in build/run/targets
    // (colour, and alpha beside it), the frame after drawFrame asked.
    void dumpTargets(SDL_GPUDevice *device);
    bool dumpPending() const { return m_dumpTargets; }

    // What the presenter shows: the scene target, recorded into `commands`.
    // False with `error` set when the GPU refused.
    struct Frame
    {
        SDL_GPUTexture *texture = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
    };
    bool render(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, uint32_t scale, Frame &out,
                std::string &error);

    // The window since the last call: records by kind, textures held, and R1-R5.
    std::string statsLine();

    void release(SDL_GPUDevice *device);

private:
    struct Image
    {
        SDL_GPUTexture *texture = nullptr;
        PixelFormat format = PixelFormat::Rgba8;
        uint32_t width = 0;
        uint32_t height = 0;
        Id palette = 0;
        uint64_t bytes = 0;
        uint8_t maxAlpha = 255u; // the largest of its texels' (an Index8's are its palette's)
        uint8_t minAlpha = 0u;   // and the smallest
        uint64_t lastDrawn = 0u; // the frame (MeshCounts::frames) that last drew it
        uint32_t scale = 1u;     // Texture::scale
        bool highCloth = false;  // place_logic.h kHighCloth
        uint8_t kind = 0u;       // material_logic.h
        uint8_t glow = 0u;       // living_logic.h GlowKind
        Bytes texels;            // the game's own, for its smaller copies (mip_logic.h); a palette's colours
    };
    struct PendingUpload
    {
        SDL_GPUTexture *texture = nullptr;
        uint32_t width = 0;
        uint32_t height = 0;
        Bytes bytes;
        Id larger = 0; // of a larger picture, its id: the draws do without it if it cannot be sent
    };

    // Every record pushed so far.
    void takeRecords(SDL_GPUDevice *device);
    void apply(SDL_GPUDevice *device, Record &record, std::string &error);
    // The draws since the last Present, when some go into one of `targets`:
    // returns the scene as it was, for the caller to put back and release.
    SDL_GPUTexture *drawOpenFrame(SDL_GPUDevice *device, const std::vector<Id> &targets);
    void copyScene(SDL_GPUCommandBuffer *commands, SDL_GPUTexture *from, SDL_GPUTexture *to);
    void count(const MeshDraw &draw);
    // The storage of a frame's draws the renderer is done with, kept for the
    // producers (keepStorage), and handed to them once a render (giveStorage).
    void keepStorage(std::vector<MeshDraw> &draws);
    void giveStorage();
    SDL_GPUTexture *createTexture(SDL_GPUDevice *device, SDL_GPUTextureFormat format, uint32_t width,
                                  uint32_t height, std::string &error);
    bool upload(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, std::string &error);
    // effects_mipmaps (mip_logic.h): a texture under one palette, its colours looked up, with its
    // smaller copies. Asked for by a draw, made before the next frame's.
    struct Smaller
    {
        SDL_GPUTexture *texture = nullptr; // none yet: asked for
        uint32_t least = 0u;               // the alpha its draw's test lets through
        uint64_t bytes = 0u;
        uint64_t lastDrawn = 0u;
    };
    std::unordered_map<uint64_t, Smaller> m_smaller; // by texture and palette
    std::unordered_map<Id, uint32_t> m_smallerOf;    // how many a texture had made
    std::vector<uint64_t> m_smallerAsked;
    uint64_t m_smallerBytes = 0u;
    SDL_GPUSampler *m_smallerSamplers[4 * 5] = {}; // [clamped u, v][taps]
    static uint64_t smallerKey(Id texture, Id palette) { return uint64_t(texture) << 32 | uint64_t(palette); }
    void makeSmaller(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands);
    void dropSmaller(SDL_GPUDevice *device, Id texture, Id palette); // of either, 0: any
    SDL_GPUSampler *smallerSampler(SDL_GPUDevice *device, bool clampU, bool clampV, uint32_t taps);
    SDL_GPUTransferBuffer *keptUpload(SDL_GPUDevice *device, uint64_t bytes);
    bool send(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, const PendingUpload *uploads, size_t count,
              std::string &error);
    bool ensureView(SDL_GPUDevice *device, std::string &error);
    void drawView(SDL_GPUCommandBuffer *commands, SDL_GPURenderPass *pass);
    void evict(SDL_GPUDevice *device);
    void letGo(SDL_GPUDevice *device, std::unordered_map<Id, Image>::iterator image);

    // Step 4b's mesh draws (native_meshes.cpp): the frame's draws into the
    // scene target, with a depth target of its own.
    bool ensureMeshes(SDL_GPUDevice *device, std::string &error);
    SDL_GPUGraphicsPipeline *meshPipeline(SDL_GPUDevice *device, uint32_t key);
    SDL_GPUGraphicsPipeline *makeMeshPipeline(SDL_GPUDevice *device, uint32_t key, bool ahead);
    SDL_GPUSampler *meshSampler(SDL_GPUDevice *device, uint32_t key);
    bool uploadMeshes(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, std::string &error);
    // The frame's draws in order, a render pass per run of draws into one
    // target (step 5a).
    bool drawShine(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, size_t last, Id target, SDL_GPUTexture *depth,
                   uint32_t width, uint32_t height, float targetW, float targetH, uint32_t scale);
    bool drawSun(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, size_t last, Id depthTarget, const SunView &sun,
                 std::string &error);
    // The scene's solid model draws once more, as drawMeshes drew them, at an equal depth:
    // what each pixel's triangle is (surface_logic.h). False: nothing drawn, or it failed.
    bool drawSurface(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, size_t last, Id depthTarget,
                     SDL_GPUTexture *depth, uint32_t width, uint32_t height, float targetW, float targetH,
                     uint32_t scale, const SunView *sun);
    bool drawFrame(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, uint32_t scale, std::string &error);
    void drawMeshes(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, SDL_GPURenderPass *pass, size_t first,
                    size_t last, Id target, bool depthAttached, float targetW, float targetH, uint32_t scale,
                    SDL_GPUTexture *copy, uint32_t copyW, uint32_t copyH);
    // A copy of `color` as it is now, kept as kFeedbackCopy's target.
    SDL_GPUTexture *copyTarget(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, SDL_GPUTexture *color,
                               uint32_t width, uint32_t height, std::string &error);
    // The map shader's uniforms for a marked map's draw (native_meshes.cpp).
    struct MapUniforms;
    void mapUniforms(const MeshDraw &draw, bool panel, float sourceW, float sourceH, uint32_t scale, MapUniforms &out);
    // m_gpuTargets' key for the copy a draw reading its own target reads.
    static constexpr Id kFeedbackCopy = 0xFFFFFFFFu;
    // A target's GPU texture (color, or depth), at least `minW` by `minH`
    // pixels: kept across frames, grown (and so cleared) when too small.
    SDL_GPUTexture *targetTexture(SDL_GPUDevice *device, Id id, bool depth, uint32_t minW, uint32_t minH,
                                  bool &fresh, std::string &error);
    void releaseMeshes(SDL_GPUDevice *device);
    // Step 7b: publishes the depth blocks the GPU copied out, and copies out
    // the ones asked since (from the last frame drawn, before this one's
    // draws), in a command buffer of its own.
    void serveDepth(SDL_GPUDevice *device);
    void releaseDepth(SDL_GPUDevice *device);
    struct MeshCounts
    {
        uint64_t drawn = 0, offscreen = 0, noTarget = 0, depthAsColor = 0, depthMismatch = 0, passes = 0;
        uint64_t noCamera = 0, noTexture = 0, noPipeline = 0, frames = 0;
        uint64_t window = 0, fromTarget = 0, sourceNotDrawn = 0, feedback = 0, copies = 0, destinationAlpha = 0;
        uint64_t overOne = 0, overOneClamped = 0; // blends weighted past 0x80: exact, and clamped
        uint64_t solid = 0, opaque = 0; // drawn with no discard; blends by an alpha of 0x80 all over, not made
        uint64_t alphaMixed = 0; // alphas that should have been stored, or read by a blend, whole (m_wholeAlpha)
        uint64_t calls = 0, joined = 0; // draw calls sent, and those drawn by the call before (RG_NATIVE_JOIN_DRAWS)
    };
    struct GpuTarget
    {
        SDL_GPUTexture *texture = nullptr;
        uint32_t width = 0, height = 0; // allocated, in host pixels
        uint32_t scale = 0;
    };

    std::vector<Record> m_drained;
    std::unordered_map<Id, Target> m_targets;
    std::unordered_map<Id, Camera> m_cameras; // the newest 2 * kCameraWindow ids at most
    Id m_newestCamera = 0;
    std::unordered_map<Id, Image> m_images;   // textures
    std::unordered_map<Id, Image> m_palettes; // as 16x1 or 256x1 RGBA
    // The textures held against a budget: the game's, and apart from them the
    // larger pictures of a pack (Texture::scale), which left to the one budget
    // would push out the textures they stand for, sent again each time.
    struct Held
    {
        std::deque<Id> order; // oldest first, those in use put back last
        uint64_t bytes = 0;
    };
    Held m_held[2];
    Held &heldOf(const Image &image) { return m_held[image.scale > 1u ? 1 : 0]; }
    std::vector<Id> m_letGo; // asked to go (a Texture of no size), gone once no draw waits for them
    std::vector<std::pair<Id, uint64_t>> m_again; // larger pictures refused, and the frame
    std::vector<PendingUpload> m_uploads;
    std::deque<Id> m_recent; // the newest textures, for the view
    Id m_sceneTarget = 0;
    uint64_t m_records[std::variant_size_v<Record>] = {};
    uint64_t m_reported[std::variant_size_v<Record>] = {};
    uint64_t m_evicted = 0, m_evictedReported = 0;
    uint64_t m_refused = 0, m_refusedReported = 0;
    Readiness m_readiness;
    Readiness m_readinessReported;
    SDL_GPUTexture *m_scene = nullptr;
    uint32_t m_sceneWidth = 0;
    uint32_t m_sceneHeight = 0;
    SDL_GPUGraphicsPipeline *m_viewPipeline = nullptr;
    SDL_GPUSampler *m_viewSampler = nullptr;
    bool m_viewFailed = false;
    bool m_textureGrid = false; // RG_NATIVE_TEXTURE_GRID=1: step 3a's view over the scene

    std::vector<MeshDraw> m_meshes;      // drawn since the last Present record, any target
    std::vector<MeshDraw> m_frameMeshes; // the frame a Present record closed
    std::vector<std::vector<Vertex>> m_spareVertices; // keepStorage's, until giveStorage
    std::vector<std::vector<uint32_t>> m_spareIndices;
    bool m_frameReady = false;
    bool m_dumpTargets = false; // the triggered dump: write the targets out
    SDL_GPUShader *m_meshVertex = nullptr;
    bool makeMoved(SDL_GPUDevice *device);
    bool m_moved = false; // movedReady, this renderer's
    SDL_GPUShader *m_movedVertex[4] = {}; // by bones (1) and sphere (2); [0] unused
    // By what a draw needs: [the blend's factor in a second output][no
    // discard][reads a texture, nothing, a target].
    SDL_GPUShader *m_meshFragments[2][2][3]{};
    // The maps' look (gs_draw.frag's map code): made when a map is first
    // drawn. [the blend's factor in a second output].
    SDL_GPUGraphicsPipeline *m_sunPipeline = nullptr;
    SDL_GPUGraphicsPipeline *m_sunMoved = nullptr; // by bones
    // What stands still, kept for the sun when the camera turns from it: the game then
    // draws it no more, and its shadow would go out with it. By its model and first corners.
    struct Standing
    {
        Material material;
        float model[16] = {};
        float middle[3] = {}, radius = 0.0f;
        bool needed = false; // its shadow can fall into the picture
        uint32_t firstIndex = 0, indices = 0, vertices = 0;
        uint32_t firstVertex = 0; // where its vertices are in the store
        int32_t vertexOffset = 0; // added to its indices, which name the buffer they came from
        uint32_t seenFor = 0; // frames on end
        uint64_t lastSeen = 0;
        uint64_t object = 0; // the game's object it was drawn for; 0 unknown
        uint64_t shape = 0;  // its vertices and texture, without its place (standing_logic.h)
        uint32_t movedFor = 0, goneFor = 0; // frames on end it was seen moved or gone
        bool kept = false;
        // As drawMeshes drew it when it was kept, for the water's mirror: its uniforms, samplers
        // and picture (0: not known, not mirrored).
        std::array<uint8_t, 160> look{};
        float fog[4] = {};
        SDL_GPUSampler *sampler = nullptr;
        Id picture = 0;
        bool looks = false;
    };
    static constexpr uint32_t kStandingVertices = 600000u, kStandingIndices = 2400000u;
    std::unordered_map<uint64_t, Standing> m_standing;
    SDL_GPUBuffer *m_standingVertices = nullptr, *m_standingIndices = nullptr;
    uint32_t m_standingVertexCount = 0, m_standingIndexCount = 0;
    // effects_place_memory: the store full, what is far off makes room for what is near.
    void packStanding(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, const float eye[3]);
    uint32_t m_sunPlace = 0;
    uint32_t m_sunTrips = 0, m_ceilingTrips = 0, m_grassTrips = 0, m_lifeTrips = 0; // g_placeTrips each has heard of
    // The grass (native_grass.cpp).
    struct GrassTile
    {
        uint32_t slot = 0u, count = 0u;
        float low = 0.0f, high = 0.0f;
        float spot[3] = {}; // its tallest clump, for a butterfly
        uint8_t colour[3] = {};   // and that one's
        bool butterflies = false; // it has one
        uint64_t last = 0u;
    };
    struct GrassDraw
    {
        uint32_t first, clumps, vertices;
    };
    logic::GrassGround m_grassGround;
    logic::CeilingMemory m_grassSeen; // which pieces have been looked at
    std::unordered_map<uint64_t, std::array<float, 3>> m_grassLight; // four corners' colours of each piece of ground times its picture's, as it was looked at
    // A ground's picture as a whole, by its texels and palette (kept, so that neither's place is used again).
    struct GroundMean
    {
        logic::GroundPicture picture;
        std::array<float, 3> colour;
    };
    std::map<std::pair<const void *, const void *>, GroundMean> m_groundMeans;
    std::array<float, 3> groundMean(const Image &img, const Material &m);
    std::unordered_map<uint64_t, GrassTile> m_grassTiles;
    std::vector<logic::GroundCorner> m_grassCorners;
    std::vector<logic::Standing> m_grassStanding;
    std::vector<GrassDraw> m_grassDrawn; // this frame's, for the surface pass
    std::vector<uint8_t> m_grassUniforms;
    float m_grassTint[3] = {1.0f, 1.0f, 1.0f}, m_grassFog[4] = {}, m_grassFogColour[3] = {}, m_grassEye[3] = {};
    bool m_grassFogged = false, m_grassFailed = false;
    uint32_t m_grassPlace = 0u;
    float m_leafClock = 0.0f;
    // Swords, guns and plates among the draws of the place (carried_logic.h).
    void tellCarried(size_t last, Id depthTarget);
    // What a piece with leaves in its texture is: such a texture often has a wall or a lawn beside them.
    enum LeafPiece : uint8_t { kLeafCards = 1, kLeafLawn = 2 };
    uint8_t leafPiece(const MeshDraw &d, const Image &image);
    bool groundPicture(const Image &image, const Material &material, logic::GroundPicture &picture) const;
    std::unordered_map<uint64_t, uint8_t> m_leafPieces;
    logic::Carried m_carriedShapes;
    std::vector<uint8_t> m_carried; // of each of the frame's draws
    SDL_GPUGraphicsPipeline *m_grassPipelines[3] = {}; // the scene, the surface pass, with Surface Detail
    SDL_GPUBuffer *m_grassClumps = nullptr;
    SDL_GPUTransferBuffer *m_grassTransfer = nullptr;
    void gatherGrass(size_t last, Id depthTarget, const float eye[3]);
    uint32_t m_grassFronts[2] = {}; // walls the camera saw from behind and from the front, by frontOf()
    void whoStands(size_t last, Id depthTarget, const float eye[3]);
    void peopleByFires(size_t last, Id depthTarget);
    bool grassReady(SDL_GPUDevice *device);
    void growGrass(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, const float eye[3], float reach);
    bool drawGrass(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, size_t last, Id depthTarget, SDL_GPUTexture *color,
                   SDL_GPUTexture *depth, float targetW, float targetH, uint32_t scale);
    void grassInto(SDL_GPUCommandBuffer *commands, SDL_GPURenderPass *pass, int which);
    void forgetGrass();
    void releaseGrass(SDL_GPUDevice *device);
    // The world straight to clip space and to the reversed depth, as clipAndDepth has a model's.
    static void worldPlacing(const Camera &camera, float clip[16], float depthRow[4]);
    // Birds, butterflies and motes (native_life.cpp).
    bool lifeReady(SDL_GPUDevice *device);
    void drawLife(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, size_t last, Id depthTarget, SDL_GPUTexture *color,
                  SDL_GPUTexture *depth, float targetW, float targetH, uint32_t scale);
    void releaseLife(SDL_GPUDevice *device);
    SDL_GPUGraphicsPipeline *m_lifePipeline = nullptr;
    SDL_GPUBuffer *m_lifeFlyers = nullptr;
    SDL_GPUTransferBuffer *m_lifeTransfer = nullptr;
    SDL_GPUSampler *m_lifeSampler = nullptr;
    // Each region's own (native_living.cpp).
    void gatherGlows(size_t last, Id depthTarget, const float eye[3]);
    void forgetGlows();
    void placeLight(size_t last, Id depthTarget);
    void livingFlyers(const float eye[3], double seconds, std::vector<logic::Flyer> &all);
    std::vector<logic::Spot> m_lamps, m_grates;
    logic::CeilingMemory m_glowSeen;
    float m_touchShare[32] = {}; // how much of each living_logic.h Touch is there
    float m_airLight[3] = {1.0f, 1.0f, 1.0f};
    bool m_airLightKnown = false;
    bool m_airKnown = false; // what the wind carries here (native_life.cpp)
    uint32_t m_airPlace = 0u;
    float m_airLeaves = 0.0f, m_airSand = 0.0f;
    bool m_lifeFailed = false, m_lifeKnown = false;
    uint32_t m_lifePlace = 0u;
    float m_lifeEye[3] = {}, m_lifeBase = 0.0f;
    // effects_roof_sticks: the solid ceilings seen in this place, kept also where no sun is.
    void rememberCeilings(size_t last, Id depthTarget, const float eye[3]);
    logic::CeilingMemory m_ceilings;
    logic::RoofMap m_roofs;
    SDL_GPUTexture *m_roofTexture = nullptr;
    SDL_GPUTransferBuffer *m_roofTransfer = nullptr;
    bool m_roofsKnown = false;
    void uploadRoofs(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands);
    uint32_t m_ceilingPlace = 0;
    float m_ceilingEye[3] = {};
    uint64_t m_sunFrame = 0;
    float m_sunEye[3] = {};
    std::vector<const Standing *> m_standingOf; // per frame mesh; null: not kept
    void keepStanding(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, size_t last, Id depthTarget,
                      const SunView &sun);
    SDL_GPUTexture *m_sunMap = nullptr;
    // The water's mirror (mirror_logic.h).
    bool drawMirror(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, size_t last, Id depthTarget,
                    const MirrorView &water, const SunView *sun, float targetW, float targetH, uint32_t scale);
    SDL_GPUTexture *m_mirror = nullptr, *m_mirrorDepth = nullptr;
    uint32_t m_mirrorW = 0, m_mirrorH = 0;
    SDL_GPUGraphicsPipeline *m_mirrorPipelines[2] = {}; // solid, blended; m_mirrorSetups' own, as the next
    SDL_GPUGraphicsPipeline *m_mirrorMoved[2][4]{};     // the same [as m_movedVertex]
    prepared::Store<uint32_t, SDL_GPUGraphicsPipeline> m_mirrorSetups{true}; // by moved * 2 + blended
    std::atomic<uint32_t> m_mirrorRefused{0u};                               // a bit for each key
    bool m_mirrorReady = false;                                              // all there or refused
    SDL_GPUGraphicsPipeline *makeMirrorPipeline(SDL_GPUDevice *device, uint32_t key, bool ahead);
    void prepareMirror(SDL_GPUDevice *device);
    bool mirrorReady(SDL_GPUDevice *device);
    SDL_GPUSampler *m_mirrorSun = nullptr;
    bool m_mirrorFailed = false;
    SDL_GPUTexture *m_shine = nullptr;
    uint32_t m_shineW = 0, m_shineH = 0;
    // The surface pass: each frame mesh's uniforms and bindings as drawMeshes drew it, kept
    // while m_look.surface is on (valid: one the pass replays).
    struct SurfaceRecord
    {
        bool valid = false;
        bool solid = false;
        uint32_t reads = 0;  // drawMeshes' fragment variant: 0 any, 1 nothing, 2 a target
        uint32_t flags = 0;  // surface_logic.h kSurface*
        float targetW = 0.0f, targetH = 0.0f;
        SDL_Rect scissor{};
        SDL_GPUTextureSamplerBinding bindings[3]{};
        // Drawn with its smaller copies: what it would be drawn with without (keepStanding keeps that).
        SDL_GPUSampler *plainSampler = nullptr;
        uint32_t plainMode[2] = {}, plainTaps = 0u;
        std::array<uint8_t, 256> draw{};     // DrawUniforms, as pushed
        std::array<uint8_t, 160> material{}; // MaterialUniforms, as pushed
        float world[16] = {};                // the draw's model to the world, from its camera's eye
    };
    std::vector<SurfaceRecord> m_surfaceRecords;
    std::vector<uint8_t> m_laidFaint; // each draw's: its picture is laid over the scene hardly to be seen
    bool m_recordSurface = false; // this frame's draws are recorded
    SDL_GPUTexture *m_surface = nullptr;
    uint32_t m_surfaceW = 0, m_surfaceH = 0;
    SDL_GPUShader *m_surfaceVertex[4] = {}; // plain, then as m_movedVertex
    prepared::Store<uint32_t, SDL_GPUGraphicsPipeline> m_surfacePipelines{true}; // by surfaceKey (native_meshes.cpp)
    std::atomic<uint32_t> m_surfaceRefused{0u};                                  // a bit for each key
    SDL_GPUGraphicsPipeline *makeSurfacePipeline(SDL_GPUDevice *device, uint32_t key, bool ahead);
    void prepareSurface(SDL_GPUDevice *device);
    bool m_surfaceFailed = false;
    SDL_GPUTexture *m_detail = nullptr; // the surface pass's second picture, the first one's size
    bool m_detailFailed = false;
    float m_detailLight[3] = {0.0f, 1.0f, 0.0f}; // the way the bumps' light comes from, eased
    bool m_detailLit = false;                    // it is known
    bool m_surfaceFogKnown = false; // drawSurface's fogged draws agreed on one colour
    float m_surfaceFog[3] = {0.0f, 0.0f, 0.0f};
    SDL_GPUGraphicsPipeline *m_shinePipelines[4] = {}; // plain, then as m_movedVertex
    bool m_shineFailed = false;
    bool m_sunFailed = false;
    SDL_GPUShader *m_mapVertex = nullptr;
    SDL_GPUShader *m_mapFragments[2]{};
    Look m_look;
    bool m_depthSampled = false; // a shader can read the depth targets
    // The corner map's lower right corner on the frame, the last frame's
    // and this one's so far, for its badge.
    float m_panelLast[2] = {-1e9f, -1e9f}, m_panelNow[2] = {-1e9f, -1e9f};
    uint64_t m_panelFrame = 0;
    bool m_dualSource = false;                   // pipelines using it can be made
    bool m_meshFailed = false;
    SDL_GPUTextureFormat m_depthFormat = SDL_GPU_TEXTUREFORMAT_INVALID;
    std::unordered_map<Id, GpuTarget> m_gpuTargets; // offscreen colors, and every depth (by its id)
    // Targets store alpha whole, as A / 0xFF, with dual-source blending.
    // Without it one output is both the alpha stored and the blend's factor,
    // A / 0x80, which stops at 1: only these targets store it whole, those
    // that hold a mask, whose values pass 0x80 (drawMeshes). With the mask's
    // size, in game pixels.
    std::unordered_map<Id, std::array<float, 2>> m_wholeAlpha;
    bool storesWholeAlpha(Id target) const { return m_dualSource || m_wholeAlpha.contains(target); }
    SDL_GPUTexture *m_white = nullptr;
    // Those the game is known to use (mesh_setups.inc) and those this player's has (setupListPath,
    // native_meshes.cpp) are made ahead, on threads. A refusal is kept: not retried every draw.
    prepared::Store<uint32_t, SDL_GPUGraphicsPipeline> m_meshPipelines{true};
    std::unordered_set<uint32_t> m_listedSetups;
    void prepareAhead(SDL_GPUDevice *device);
    SDL_GPUSampler *m_meshSamplers[8] = {};
    SDL_GPUBuffer *m_vertexBuffer = nullptr;
    SDL_GPUBuffer *m_indexBuffer = nullptr;
    uint32_t m_vertexCapacity = 0, m_indexCapacity = 0;
    // The kept vertices (KeptVertices): filled from the start on, by id, and
    // started over when full.
    SDL_GPUBuffer *m_keptBuffer = nullptr;
    uint32_t m_keptCapacity = 0, m_keptUsed = 0; // in vertices
    std::unordered_map<uint64_t, uint32_t> m_keptAt;
    SDL_GPUBuffer *m_keptBones = nullptr; // beside m_keptBuffer, vertex by vertex
    uint32_t m_keptBonesCapacity = 0;     // in bytes
    SDL_GPUBuffer *m_paletteBuffer = nullptr;
    uint32_t m_paletteCapacity = 0;
    std::vector<uint32_t> m_paletteAt; // per frame mesh: its palette's first row
    std::vector<uint32_t> m_keptBase; // per frame mesh: its first kept vertex
    std::vector<const KeptVertices *> m_keptNew; // this frame's, to upload
    // Rounder Shapes: into how many parts the edges of each kept run are cut (1: left as it is),
    // the new corners standing right behind the run's own in the buffer.
    std::unordered_map<uint64_t, int> m_keptParts;
    std::unordered_map<uint64_t, std::vector<uint32_t>> m_keptWays; // and its own corners' smooth ways
    int m_roundedAt = 0; // the levels they were made at
    int partsOf(const MeshDraw &d) const;
    void roundNew(std::vector<logic::Rounded> &out);
    // Per frame mesh, what every pass draws of it: `count` indices from `first`, and with those left
    // out for facing away `all`.
    struct Drawn
    {
        uint32_t first = 0u, count = 0u, all = 0u;
    };
    std::vector<Drawn> m_drawn;
    SDL_GPUTransferBuffer *m_meshTransfer = nullptr;
    uint32_t m_transferCapacity = 0;
    std::vector<uint32_t> m_firstIndex; // per frame mesh, into the index buffer (indices into the whole vertex buffer)
    std::vector<uint32_t> m_firstVertex; // per frame mesh, its first vertex in its vertex buffer
    SDL_GPUBuffer *vertexBufferOf(const MeshDraw &d) const;
    void bindVertices(SDL_GPURenderPass *pass, const MeshDraw &d, SDL_GPUBuffer *&bound) const;
    void bindMoved(SDL_GPURenderPass *pass, const MeshDraw &d, bool &bound) const;
    std::vector<uint8_t> m_maxAlpha, m_minAlpha; // per frame mesh: its vertices' largest and smallest alpha
    MeshCounts m_meshCounts, m_meshReported;
    // Step 7b's depth reads in flight (one copy at a time).
    SDL_GPUTransferBuffer *m_upload = nullptr; // keptUpload
    uint64_t m_uploadBytes = 0;
    SDL_GPUTransferBuffer *m_depthDownload = nullptr;
    uint32_t m_depthDownloadBytes = 0;
    SDL_GPUFence *m_depthFence = nullptr;
    std::vector<std::pair<uint32_t, DepthBlock>> m_depthCopied; // the read's index, its block
    uint32_t m_depthCopyScale = 1;
    uint32_t m_frameScale = 0; // the scale the last frame was drawn at; 0 none yet
    bool m_depthFailed = false;
    struct DepthCounts
    {
        uint64_t asked = 0, copied = 0, published = 0, noTarget = 0, waiting = 0, unserved = 0;
    };
    DepthCounts m_depthCounts, m_depthReported;
    uint64_t m_colorReads = 0, m_colorReadsFailed = 0, m_colorReadsReported = 0, m_colorFailedReported = 0;

    // The scene recording (scene_record.h), only with RG_RECORD: what it needs that the renderer
    // does not keep. Each texture's and palette's texels as last uploaded, and how many times its
    // id was uploaded; and for each caster kept for the sun, its geometry and the texels it was
    // kept with, to tell when its cutout no longer matches.
    struct RecordedTexels
    {
        Bytes bytes;
        uint32_t generation = 0;
        PixelFormat format = PixelFormat::Rgba8;
        uint16_t width = 0, height = 0; // a palette's: entries by 1
        Id palette = 0;
        uint8_t scale = 1;
    };
    std::unordered_map<Id, RecordedTexels> m_recordTextures, m_recordPalettes;
    struct RecordedKeep
    {
        uint64_t geometry = 0; // its hash
        std::shared_ptr<const std::vector<uint8_t>> blob; // geometry.bin's record of it
        RecordedTexels texture, palette; // as they were when it was kept
        uint64_t keptAt = 0;             // the frame (MeshCounts::frames)
        uint32_t cut = 0;                // the cutout drawn with then (0 none, 1 texture, 2 palette)
    };
    std::unordered_map<uint64_t, RecordedKeep> m_recordKept;
    std::string m_recordLetGo; // this frame's casters let go, as JSON
    uint32_t cutNow(const Material &m) const;
    uint64_t recordGeometry(const MeshDraw &d, std::shared_ptr<const std::vector<uint8_t>> *blob = nullptr);
    void recordTexels(const RecordedTexels &t, Id id, bool palette);
    void recordFrame(size_t last, Id depthTarget, const SunView *sun, const float view[16]);
};
} // namespace dq8::gfx::native
