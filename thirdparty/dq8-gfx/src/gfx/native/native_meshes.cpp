// The native pipeline's mesh draws (Rogue Galaxy: added; the game's
// docs/NATIVE-PIPELINE.md steps 4b and 5a): the frame's MeshDraw records,
// in order, into the targets they name. Depth targets are float, reversed
// (cleared to 0 at their first use in a frame, nearer is greater, as the
// game compares). Nothing of the GS here.

#include "gfx/prepared.h"
#include "gfx/native/native_pipeline.h"
#include "gfx/backends/sdlgpu/sdlgpu_window.h"
#include "gfx/native/scene_record.h"
#include "gfx/native/scene_record_logic.h"
#include "gfx/native/mip_logic.h"
#include "gfx/native/standing_logic.h"
#include "gfx/native/surface_logic.h"
#include "gfx/native/detail_logic.h"

#include "gfx/native/mirror_logic.h"
#include "native_mesh.frag.spv.h"
#include "native_mesh.frag.reads0.spv.h"
#include "native_mesh.frag.reads3.spv.h"
#include "native_mesh.frag.solid.spv.h"
#include "native_mesh.frag.solid.reads0.spv.h"
#include "native_mesh.frag.solid.reads3.spv.h"
#include "native_mesh.frag.dual.spv.h"
#include "native_mesh.frag.dual.reads0.spv.h"
#include "native_mesh.frag.dual.reads3.spv.h"
#include "native_mesh.frag.dual.solid.spv.h"
#include "native_mesh.frag.dual.solid.reads0.spv.h"
#include "native_mesh.frag.dual.solid.reads3.spv.h"
#include "native_mesh.vert.spv.h"
#include "native_mesh.vert.surface.spv.h"
#include "native_mesh.frag.surface.spv.h"
#include "native_mesh.frag.mirror.spv.h"
#include "native_mesh.frag.surface.reads0.spv.h"
#include "native_mesh.frag.surface.reads3.spv.h"
#include "native_mesh.frag.solid.surface.spv.h"
#include "native_mesh.frag.solid.surface.reads0.spv.h"
#include "native_mesh.frag.solid.surface.reads3.spv.h"
#include "native_mesh.frag.surface.detail.spv.h"
#include "native_mesh.frag.surface.detail.reads0.spv.h"
#include "native_mesh.frag.surface.detail.reads3.spv.h"
#include "native_mesh.frag.solid.surface.detail.spv.h"
#include "native_mesh.frag.solid.surface.detail.reads0.spv.h"
#include "native_mesh.frag.solid.surface.detail.reads3.spv.h"
#include "native_map.vert.spv.h"
#include "shine.frag.spv.h"
#include "sun_shadow.frag.spv.h"
#include "sun_shadow.vert.spv.h"
#include "gs_draw.frag.map.spv.h"
#include "gs_draw.frag.dual.map.spv.h"
#include "native_mesh.vert.bones.spv.h"
#include "native_mesh.vert.sphere.spv.h"
#include "native_mesh.vert.bones.sphere.spv.h"
#include "native_mesh.vert.surface.bones.spv.h"
#include "native_mesh.vert.surface.sphere.spv.h"
#include "native_mesh.vert.surface.bones.sphere.spv.h"
#include "sun_shadow.vert.bones.spv.h"

#include <fstream>
#include <algorithm>
#include <thread>
#include <chrono>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <cstdio>
#include <set>
#include <cstdlib>
#include <type_traits>

namespace dq8::gfx::native
{
extern std::atomic<bool> g_movedReady; // native_pipeline.cpp
namespace
{
// A vertex as the mesh shader takes it: the record's own, copied whole.
using GpuVertex = Vertex;
static_assert(offsetof(GpuVertex, position) == 0u && offsetof(GpuVertex, uv) == 12u &&
                  offsetof(GpuVertex, color) == 20u && offsetof(GpuVertex, fog) == 36u && sizeof(GpuVertex) == 40u,
              "tightly packed");
static_assert(std::is_trivially_copyable_v<GpuVertex>);

struct DrawUniforms
{
    float clip[16];
    float viewport[16];
    float target[4];
    float fog[4];
    float depthRow[4];   // reversed depth (w - z) / 2 straight from the position
    float depthLimit[4]; // x: the program's depthMax as this depth (times w); y: 1 when it applies
    float bones[4];      // x: the first row of the draw's palette (the bones' shader alone reads it); y: the model's size; z: 1 with smooth ways in its vertices (round_logic.h)
    float color[4];      // of every vertex moved by the GPU
    float sphere[2][4];  // u and v from the normal
};

struct MaterialUniforms
{
    uint32_t mode[4];
    uint32_t test[4];
    float size[4];
    float blend[4];
    float fogColor[4];
    float texa[4];
    uint32_t region[4]; // min u, max u, min v, max v (the GS's CLAMP)
    uint32_t wrap[4];   // u, v: 0 repeat, 1 clamp, 2 region clamp, 3 region repeat
    // x: what the source target's alpha is a fraction of, y: what the one
    // written is, z: 1 FBA, 2 Material::markAlpha, w: anisotropic taps
    float alpha[4];
};
static_assert(sizeof(DrawUniforms) == 64u * 4u && sizeof(MaterialUniforms) == 36u * 4u,
              "no padding: two calls' uniforms are compared byte for byte");

// One indexed draw call and the state drawMeshes sends with it. Two calls in
// a row with the same state, the second's indices right after the first's,
// draw the same triangles in the same order as one call: drawMeshes sends
// them as one (RG_NATIVE_JOIN_DRAWS).
struct DrawCall
{
    SDL_GPUBuffer *vertexBuffer = nullptr;
    SDL_GPUGraphicsPipeline *pipeline = nullptr;
    bool bones = false, sphere = false;
    bool blendConstant = false; // sets the blend constants to blendFactor (a FIX blend)
    float blendFactor = 0.0f;
    DrawUniforms du{};
    SDL_GPUTextureSamplerBinding bindings[3]{};
    SDL_Rect scissor{};
    MaterialUniforms mu{};
    // A map's own uniforms, in place of mu, as bytes (Renderer::MapUniforms; Rogue Galaxy: added).
    uint32_t mapBytes = 0;
    alignas(16) std::array<uint8_t, 128> map{};
    uint32_t firstIndex = 0, count = 0;
};

bool sameState(const DrawCall &a, const DrawCall &b)
{
    if (a.vertexBuffer != b.vertexBuffer || a.pipeline != b.pipeline || a.blendConstant != b.blendConstant ||
        (a.blendConstant && std::memcmp(&a.blendFactor, &b.blendFactor, sizeof(float)) != 0))
        return false;
    for (int i = 0; i < 3; ++i)
        if (a.bindings[i].texture != b.bindings[i].texture || a.bindings[i].sampler != b.bindings[i].sampler)
            return false;
    return a.scissor.x == b.scissor.x && a.scissor.y == b.scissor.y && a.scissor.w == b.scissor.w &&
           a.scissor.h == b.scissor.h && a.mapBytes == 0u && b.mapBytes == 0u &&
           std::memcmp(&a.du, &b.du, sizeof(a.du)) == 0 && std::memcmp(&a.mu, &b.mu, sizeof(a.mu)) == 0;
}

// RG_NATIVE_JOIN_DRAWS=0: every call sent apart, as before.
bool joinDraws()
{
    static const bool on = [] {
        const char *v = std::getenv("RG_NATIVE_JOIN_DRAWS");
        return !(v && std::strcmp(v, "0") == 0);
    }();
    return on;
}

// The surface pass's vertex uniforms: the scene draw's, then model to the world from the eye
// (native_mesh.vert DQ8_SURFACE).
struct SurfaceDrawUniforms
{
    DrawUniforms draw;
    float world[16];
};
// Its pixel uniforms: the flags, and with Surface Detail the rest (native_mesh.frag DQ8_DETAIL).
struct SurfaceDetailUniforms
{
    float flags[4];
    float detail[4]; // the grain, the bumps, how the draw blends
    float light[4];  // the way the bumps' light comes from
    float scale[4];  // the grain's cells to a texel, the fewest texels to a pixel with bumps
    float sand[4];   // where the eye is, and how deep the ripples on sand are
};
static_assert(offsetof(SurfaceDrawUniforms, world) == sizeof(DrawUniforms), "the shader's block, in order");
static_assert(sizeof(DrawUniforms) <= 256u && sizeof(MaterialUniforms) <= 160u, "Renderer::SurfaceRecord holds them");

// a x b x c in double, rounded once: the clip matrix of a model under a
// camera, and the reversed-depth row taken from it before rounding.
// (w - z) / 2 computed in the shader from a float matrix loses most of its
// bits to cancellation (w and z are nearly equal over most of the scene),
// and two meshes on one surface (a wall and the light laid on it, terrain
// layers) then got different depths and fought.
//
// The program's depthScale S multiplies the window depth Z = V22 z/w + V32
// (V the camera's viewport). With d = (1 - z/w) / 2 that is
// d' = S d + (1 - S)(1 + V32 / V22) / 2, the constant times w folded into
// the row. Without it a decal (S = 1.01) tied the surface it lies on and
// lost about half its pixels each frame where the GS has it hundreds of
// units in front.
void clipAndDepth(const float a[16], const float b[16], const float c[16], float clip[16], float depthRow[4],
                  double depthScale, double depthConstant)
{
    double ab[16], abc[16];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
        {
            double sum = 0.0;
            for (int k = 0; k < 4; ++k)
                sum += double(a[i * 4 + k]) * double(b[k * 4 + j]);
            ab[i * 4 + j] = sum;
        }
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
        {
            double sum = 0.0;
            for (int k = 0; k < 4; ++k)
                sum += ab[i * 4 + k] * double(c[k * 4 + j]);
            abc[i * 4 + j] = sum;
        }
    for (int i = 0; i < 16; ++i)
        clip[i] = float(abc[i]);
    // Row vectors: clip_j = sum_i p_i M[i][j]; w is column 3, z column 2.
    for (int i = 0; i < 4; ++i)
        depthRow[i] = float(depthScale * 0.5 * (abc[i * 4 + 3] - abc[i * 4 + 2]) + depthConstant * abc[i * 4 + 3]);
}

// The pipeline's state as one key: depth compare (3 bits), depth write (1),
// depth used at all (1), color write mask (4), a depth target attached to
// the pass (1), blending (1), its source and destination factors (3 each)
// and op (2), the source alpha from the shader's second output (1), the
// shader with no discard (1), what it reads (2: a texture, nothing, a target,
// or a map's picture: the map shader).
constexpr uint32_t kReadsMap = 3u;
uint32_t pipelineKey(const Material &m, bool attached, bool dualSource = false, bool solid = false,
                     uint32_t reads = 0u)
{
    const bool depth = m.depthTest != Compare::Always || m.depthWrite;
    uint32_t key = static_cast<uint32_t>(m.depthTest) | (m.depthWrite ? 1u << 3 : 0u) | (depth ? 1u << 4 : 0u) |
                   (static_cast<uint32_t>(m.colorWrite & 0xFu) << 5) | (attached ? 1u << 9 : 0u) |
                   (solid ? 1u << 20 : 0u) | (reads << 21);
    if (m.blending)
        key |= (1u << 10) | (static_cast<uint32_t>(m.srcFactor) << 11) | (static_cast<uint32_t>(m.dstFactor) << 14) |
               (static_cast<uint32_t>(m.blendOp) << 17) | (dualSource ? 1u << 19 : 0u);
    return key;
}

// A vertex's alpha as the shader takes it.
uint8_t vertexAlpha(float a)
{
    return static_cast<uint8_t>(std::clamp(a + 1.0f / 256.0f, 0.0f, 255.0f));
}

// A window-space draw's triangles in runs, in order, for the steps of Over:
// those whose alpha can pass 0x80 (by their vertices', `passes`; or `all`)
// apart from those it cannot, and the former cut where one lies over another
// of its run (a letter over the one before), since a run is drawn whole, one
// step after the other.
struct OverRun
{
    uint32_t first = 0, count = 0; // indices
    bool over = false;
};

template <typename Passes>
const std::vector<OverRun> &overRuns(const MeshDraw &d, bool all, const Passes &passes)
{
    struct Box
    {
        float x0, y0, x1, y1;
        bool operator==(const Box &) const = default;
    };
    static thread_local std::vector<OverRun> runs;
    static thread_local std::vector<Box> boxes; // the open run's, a sprite's two triangles as one
    runs.clear();
    boxes.clear();
    uint32_t sameBox = 0u;
    const std::vector<Vertex> &list = d.vertexList();
    for (uint32_t k = 0; k + 3u <= d.indices.size(); k += 3u)
    {
        const Vertex &a = list[d.indices[k]], &b = list[d.indices[k + 1u]], &c = list[d.indices[k + 2u]];
        const bool over = all || passes(vertexAlpha(std::max({a.color[3], b.color[3], c.color[3]})));
        const Box box{std::min({a.position[0], b.position[0], c.position[0]}),
                      std::min({a.position[1], b.position[1], c.position[1]}),
                      std::max({a.position[0], b.position[0], c.position[0]}),
                      std::max({a.position[1], b.position[1], c.position[1]})};
        bool open = !runs.empty() && runs.back().over == over;
        if (over && open)
        {
            if (sameBox == 1u && boxes.back() == box)
                sameBox = 2u; // the sprite's other half
            else
            {
                sameBox = 1u;
                for (const Box &o : boxes)
                    if (box.x0 < o.x1 && o.x0 < box.x1 && box.y0 < o.y1 && o.y0 < box.y1)
                        open = false;
                if (!open)
                    boxes.clear();
                boxes.push_back(box);
            }
        }
        else if (over)
        {
            boxes.assign(1u, box);
            sameBox = 1u;
        }
        if (open)
            runs.back().count += 3u;
        else
            runs.push_back({k, 3u, over});
    }
    return runs;
}

// Whether a window-space draw with texel UVs takes about one texel a pixel,
// upright, in each of its triangles.
bool texelForPixel(const MeshDraw &d)
{
    const auto near = [](float value, float wanted) { return std::abs(value - wanted) < 0.05f; };
    const std::vector<Vertex> &list = d.vertexList();
    for (size_t k = 0; k + 3u <= d.indices.size(); k += 3u)
    {
        const Vertex &a = list[d.indices[k]], &b = list[d.indices[k + 1u]], &c = list[d.indices[k + 2u]];
        const float x1 = b.position[0] - a.position[0], y1 = b.position[1] - a.position[1];
        const float x2 = c.position[0] - a.position[0], y2 = c.position[1] - a.position[1];
        const float det = x1 * y2 - x2 * y1;
        if (det == 0.0f)
            continue; // covers nothing
        const float u1 = b.uv[0] - a.uv[0], v1 = b.uv[1] - a.uv[1], u2 = c.uv[0] - a.uv[0], v2 = c.uv[1] - a.uv[1];
        if (!near((u1 * y2 - u2 * y1) / det, 1.0f) || !near((u2 * x1 - u1 * x2) / det, 0.0f) ||
            !near((v1 * y2 - v2 * y1) / det, 0.0f) || !near((v2 * x1 - v1 * x2) / det, 1.0f))
            return false;
    }
    return true;
}

SDL_GPUBlendFactor blendFactor(BlendFactor f, bool dualSource)
{
    switch (f)
    {
    case BlendFactor::Zero: return SDL_GPU_BLENDFACTOR_ZERO;
    case BlendFactor::One: return SDL_GPU_BLENDFACTOR_ONE;
    case BlendFactor::SrcAlpha:
        return dualSource ? SDL_GPU_BLENDFACTOR_SRC1_ALPHA : SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    case BlendFactor::InvSrcAlpha:
        return dualSource ? SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC1_ALPHA : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    case BlendFactor::DstAlpha: return SDL_GPU_BLENDFACTOR_DST_ALPHA;
    case BlendFactor::InvDstAlpha: return SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA;
    case BlendFactor::Fixed: return SDL_GPU_BLENDFACTOR_CONSTANT_COLOR;
    case BlendFactor::InvFixed: return SDL_GPU_BLENDFACTOR_ONE_MINUS_CONSTANT_COLOR;
    }
    return SDL_GPU_BLENDFACTOR_ONE;
}

SDL_GPUCompareOp compareOp(Compare c)
{
    switch (c)
    {
    case Compare::Always: return SDL_GPU_COMPAREOP_ALWAYS;
    case Compare::Never: return SDL_GPU_COMPAREOP_NEVER;
    case Compare::Less: return SDL_GPU_COMPAREOP_LESS;
    case Compare::LessEqual: return SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    case Compare::Equal: return SDL_GPU_COMPAREOP_EQUAL;
    case Compare::GreaterEqual: return SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
    case Compare::Greater: return SDL_GPU_COMPAREOP_GREATER;
    case Compare::NotEqual: return SDL_GPU_COMPAREOP_NOT_EQUAL;
    }
    return SDL_GPU_COMPAREOP_ALWAYS;
}

// The largest source alpha a draw can have, by its vertices' largest and its
// texture's, as the shader combines them; by their smallest, the smallest.
uint32_t boundAlpha(const Material &m, bool textured, uint32_t vertex, uint32_t texel)
{
    if (!textured || !m.textureAlpha)
        return vertex;
    switch (m.function)
    {
    case TextureFunction::Modulate: return std::min(vertex * texel / 128u, 255u);
    case TextureFunction::Highlight: return std::min(vertex + texel, 255u);
    default: return texel;
    }
}

// Whether no alpha from `least` to `most` fails the test.
bool alwaysPasses(Compare test, uint32_t ref, uint32_t least, uint32_t most)
{
    switch (test)
    {
    case Compare::Always: return true;
    case Compare::Never: return false;
    case Compare::Less: return most < ref;
    case Compare::LessEqual: return most <= ref;
    case Compare::Equal: return least == ref && most == ref;
    case Compare::GreaterEqual: return least >= ref;
    case Compare::Greater: return least > ref;
    case Compare::NotEqual: return least > ref || most < ref;
    }
    return false;
}

// A window-space rectangle over all of a target's first `width` by `height`
// pixels (the last can be cut, toLastPixel in src/native_producer.cpp).
bool covers(const MeshDraw &d, float width, float height)
{
    if (d.hasModel || d.vertices.size() != 4u || d.indices.size() != 6u || d.material.alphaTest != Compare::Always ||
        d.material.depthTest != Compare::Always || d.material.destinationAlphaTest >= 0 || d.scissor.x0 > 0 ||
        d.scissor.y0 > 0 || float(d.scissor.x1) < width || float(d.scissor.y1) < height)
        return false;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const Vertex &v : d.vertices)
    {
        x0 = std::min(x0, v.position[0]);
        y0 = std::min(y0, v.position[1]);
        x1 = std::max(x1, v.position[0]);
        y1 = std::max(y1, v.position[1]);
    }
    return x0 <= 0.0f && y0 <= 0.0f && x1 >= width - 1.0f && y1 >= height - 1.0f;
}

// The shader's `wrap.z`: how a blend whose factor C (As, or FIX) passes 1.0
// is made. The GS's factors go to 255 / 128; a GPU's stop at 1, and what is
// blended into an 8-bit target is clamped before the blend too.
enum class Over : uint32_t
{
    None,
    // Cs * C in the shader, with Cd whole or gone: exact.
    Weighted,
    // (Cs - Cd) * C + Cd, the usual blend, is Cs * C - Cd * (C - 1) for a C
    // over 1: subtracted in two steps that each stay within 0 and 1, so the
    // GS's clamp comes out of the two. With S = Cs * C:
    Within, // the pixels where C is at most 1, as any draw's
    First,  // the others: Cd = max(0, Cd * (C - 1) - max(0, S - 1))
    Second, // and then Cd = min(1, S) - Cd
    // Added or taken away by an As of at most 1: weighed in the shader too,
    // so one output does. The blend's factor in a second one halves what the
    // GPU draws.
    Added,
};

// DQ8_GFX_GPU_TIMES=1 (the GS backend's, docs/DEVELOPMENT.md): what follows
// in `commands` is timed on the GPU under `what`.
bool gpuTimes()
{
    static const bool on = [] {
        const char *v = std::getenv("DQ8_GFX_GPU_TIMES");
        return v && *v && *v != '0';
    }();
    return on;
}
void timeLabel(SDL_GPUCommandBuffer *commands, const std::string &what)
{
    if (gpuTimes())
        SDL_InsertGPUDebugLabel(commands, what.c_str());
}

bool growBuffer(SDL_GPUDevice *device, SDL_GPUBuffer *&buffer, uint32_t &capacity, uint32_t needed,
                SDL_GPUBufferUsageFlags usage, std::string &error)
{
    if (buffer && capacity >= needed)
        return true;
    if (buffer)
        SDL_ReleaseGPUBuffer(device, buffer);
    uint32_t size = std::max<uint32_t>(capacity, 1u << 20);
    while (size < needed)
        size *= 2u;
    SDL_GPUBufferCreateInfo info{};
    info.usage = usage;
    info.size = size;
    buffer = SDL_CreateGPUBuffer(device, &info);
    capacity = buffer ? size : 0u;
    if (!buffer)
        error = std::string("SDL_CreateGPUBuffer(native meshes): ") + SDL_GetError();
    return buffer != nullptr;
}

// A map picture's draw to the screen, marked by the game side with a vertex
// colour of g == r - 1 and b == r - 3, or r - 4 for the corner's panel
// (square_minimap.cpp).
bool markedMap(const MeshDraw &d, bool &panel)
{
    if (d.hasModel || d.vertices.size() < 3u || d.indices.size() < 3u)
        return false;
    panel = true;
    for (const Vertex &v : d.vertices)
    {
        const float r = v.color[0], g = v.color[1], b = v.color[2];
        if (r < 32.0f || g + 1.0f != r || (b + 3.0f != r && b + 4.0f != r))
            return false;
        panel = panel && b + 4.0f == r;
    }
    return true;
}

// The game side's mark after the last of the 3D scene, before its 2D: an
// unseen sprite of this colour (scene_blur.cpp).
bool sceneEnds(const MeshDraw &d)
{
    if (d.hasModel || d.material.texture != 0u || d.material.sourceTarget != 0u || d.vertices.empty())
        return false;
    for (const Vertex &v : d.vertices)
        if (v.color[0] != kSceneEnd[0] || v.color[1] != kSceneEnd[1] || v.color[2] != kSceneEnd[2] ||
            v.color[3] != 0.0f)
            return false;
    return true;
}
// The kept vertices' buffer when first made (10 MiB): a street in view
// is some 80,000.
constexpr uint32_t kKeptVertices = 262144u;

// RG_DEPTH_RANGE_LOG=1: two cameras that draw into one depth picture with different ranges of the
// game's depth, each pair told once. Every camera's depth is taken as if its range were the whole
// one (drawMeshes), so what a camera kept for the far end of the range draws would come out in
// front of a wall. The Deck Galaxy fork found such a layer (its 5f214223).
void noteDepthRange(Id target, Id camera, float v22, float v32, uint64_t frame)
{
    static const bool on = [] {
        const char *value = std::getenv("RG_DEPTH_RANGE_LOG");
        return value && *value && *value != '0';
    }();
    if (!on)
        return;
    struct Range
    {
        uint64_t frame = ~0ull;
        float v22 = 0.0f, v32 = 0.0f;
        Id camera = 0u;
    };
    static std::unordered_map<Id, Range> ranges; // the first of the frame, by depth picture
    static std::set<std::array<float, 4>> told;
    Range &r = ranges[target];
    if (r.frame != frame)
        r = {frame, v22, v32, camera};
    else if ((r.v22 != v22 || r.v32 != v32) && told.insert({r.v22, r.v32, v22, v32}).second)
        std::fprintf(stderr, "[depth-range] frame %llu, depth %u: camera %u has %.0f and %.0f, camera %u %.0f and %.0f\n",
                     static_cast<unsigned long long>(frame), target, r.camera, r.v22, r.v32, camera, v22, v32);
}

// DQ8_GFX_NO_DUAL_SOURCE=1: as on a device without dual-source blending.
bool noDualSource()
{
    const char *value = std::getenv("DQ8_GFX_NO_DUAL_SOURCE");
    return value && *value && *value != '0';
}
} // namespace

// gs_draw.frag's FragmentParams.
struct Renderer::MapUniforms
{
    uint32_t control[4];
    float fog[4];
    float textureSize[4];
    float region[4];
    float misc[4];
    uint32_t blend[4];
};

void Renderer::mapUniforms(const MeshDraw &d, bool panel, float sourceW, float sourceH, uint32_t scale,
                           MapUniforms &out)
{
    const Material &m = d.material;
    out = {};
    // Its feature bits: textured, texel UVs, the texel's alpha, an alpha
    // test, the map's look and the corner's panel.
    out.control[0] = 1u | 2u | (m.textureAlpha ? 4u : 0u) | (1u << 11u) | (panel ? 1u << 12u : 0u);
    if (m.alphaTest != Compare::Always && m.alphaFail == AlphaFail::Nothing)
        out.control[0] |= 16u;
    // The GS's order of the comparisons begins never, always.
    out.control[1] = m.alphaTest == Compare::Always  ? 1u
                     : m.alphaTest == Compare::Never ? 0u
                                                     : static_cast<uint32_t>(m.alphaTest);
    out.control[2] = static_cast<uint32_t>(m.function);
    out.control[3] = 1u | (1u << 2u); // clamped
    out.fog[3] = float(m.alphaRef) / 255.0f;
    out.textureSize[0] = sourceW;
    out.textureSize[1] = sourceH;
    out.textureSize[2] = 1.0f / sourceW;
    out.textureSize[3] = 1.0f / sourceH;
    out.misc[0] = 1.0f;
    out.misc[1] = float(scale);
    if (!panel)
        return;
    // The corner map's floor badge, as the GS backend places it: the window
    // scrolls over the picture as the leader walks, so its centre is found
    // from the draw, the window's lower right corner on the frame (the
    // furthest of its pieces' corners, last frame's) taken into the picture
    // through this piece's own mapping of frame to texels.
    if (m_panelFrame != m_meshCounts.frames)
    {
        m_panelFrame = m_meshCounts.frames;
        if (m_panelNow[0] > -1e8f)
            std::copy_n(m_panelNow, 2, m_panelLast);
        m_panelNow[0] = m_panelNow[1] = -1e9f;
    }
    for (const Vertex &v : d.vertices)
        for (int i = 0; i < 2; ++i)
            m_panelNow[i] = std::max(m_panelNow[i], v.position[i]);
    const float *corner = m_panelLast[0] > -1e8f ? m_panelLast : m_panelNow;
    const Vertex &a = d.vertices[d.indices[0]], &b = d.vertices[d.indices[1]], &c = d.vertices[d.indices[2]];
    const double x1 = b.position[0] - a.position[0], y1 = b.position[1] - a.position[1];
    const double x2 = c.position[0] - a.position[0], y2 = c.position[1] - a.position[1];
    const double det = x1 * y2 - x2 * y1;
    if (std::abs(det) < 1e-6)
        return;
    for (int i = 0; i < 2; ++i)
    {
        const double d1 = b.uv[i] - a.uv[i], d2 = c.uv[i] - a.uv[i];
        const double across = (d1 * y2 - d2 * y1) / det, down = (x1 * d2 - x2 * d1) / det;
        out.region[1 + i] = float(a.uv[i] + across * (corner[0] - a.position[0]) +
                                  down * (corner[1] - a.position[1])) -
                            m_look.badgeRadius - 7.0f;
    }
    out.region[0] = m_look.badgeFloor;
    out.region[3] = m_look.badgeRadius;
}

bool Renderer::ensureMeshes(SDL_GPUDevice *device, std::string &error)
{
    if (m_meshFailed)
        return false;
    if (m_meshVertex && m_meshFragments[0][0][0])
        return true;
    m_meshFailed = true; // until made
    if (!(SDL_GetGPUShaderFormats(device) & SDL_GPU_SHADERFORMAT_SPIRV))
    {
        error = "no SPIR-V: the native mesh shaders have no other build yet";
        return false;
    }
    SDL_GPUShaderCreateInfo vertexInfo{};
    vertexInfo.code = reinterpret_cast<const uint8_t *>(kNativeMeshVertSpirv);
    vertexInfo.code_size = sizeof(kNativeMeshVertSpirv);
    vertexInfo.entrypoint = "main";
    vertexInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
    vertexInfo.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    vertexInfo.num_uniform_buffers = 1u;
    m_meshVertex = prepared::shader(device, &vertexInfo);
    static const struct
    {
        const void *code;
        size_t size;
    } kFragments[2][2][3] = {
        {{{kNativeMeshFragSpirv, sizeof(kNativeMeshFragSpirv)},
          {kNativeMeshReads0FragSpirv, sizeof(kNativeMeshReads0FragSpirv)},
          {kNativeMeshReads3FragSpirv, sizeof(kNativeMeshReads3FragSpirv)}},
         {{kNativeMeshSolidFragSpirv, sizeof(kNativeMeshSolidFragSpirv)},
          {kNativeMeshSolidReads0FragSpirv, sizeof(kNativeMeshSolidReads0FragSpirv)},
          {kNativeMeshSolidReads3FragSpirv, sizeof(kNativeMeshSolidReads3FragSpirv)}}},
        {{{kNativeMeshDualFragSpirv, sizeof(kNativeMeshDualFragSpirv)},
          {kNativeMeshDualReads0FragSpirv, sizeof(kNativeMeshDualReads0FragSpirv)},
          {kNativeMeshDualReads3FragSpirv, sizeof(kNativeMeshDualReads3FragSpirv)}},
         {{kNativeMeshDualSolidFragSpirv, sizeof(kNativeMeshDualSolidFragSpirv)},
          {kNativeMeshDualSolidReads0FragSpirv, sizeof(kNativeMeshDualSolidReads0FragSpirv)},
          {kNativeMeshDualSolidReads3FragSpirv, sizeof(kNativeMeshDualSolidReads3FragSpirv)}}}};
    const auto makeFragments = [&](bool dual) {
        for (int solid = 0; solid < 2; ++solid)
            for (int reads = 0; reads < 3; ++reads)
            {
                SDL_GPUShaderCreateInfo info{};
                info.code = static_cast<const uint8_t *>(kFragments[dual][solid][reads].code);
                info.code_size = kFragments[dual][solid][reads].size;
                info.entrypoint = "main";
                info.format = SDL_GPU_SHADERFORMAT_SPIRV;
                info.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
                info.num_samplers = 3u;
                info.num_uniform_buffers = 1u;
                if (!(m_meshFragments[dual][solid][reads] = prepared::shader(device, &info)))
                    return false;
            }
        return true;
    };
    if (!m_meshVertex || !makeFragments(false))
    {
        error = std::string("SDL_CreateGPUShader(native mesh): ") + SDL_GetError();
        return false;
    }
    // The map's: without them it is not drawn.
    {
        SDL_GPUShaderCreateInfo shader{};
        shader.entrypoint = "main";
        shader.format = SDL_GPU_SHADERFORMAT_SPIRV;
        shader.num_uniform_buffers = 1u;
        shader.code = reinterpret_cast<const uint8_t *>(kNativeMapVertSpirv);
        shader.code_size = sizeof(kNativeMapVertSpirv);
        shader.stage = SDL_GPU_SHADERSTAGE_VERTEX;
        m_mapVertex = prepared::shader(device, &shader);
        shader.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        shader.num_samplers = 1u;
        for (const bool dual : {false, true})
        {
            shader.code = reinterpret_cast<const uint8_t *>(dual ? kGsDrawMapDualFragSpirv : kGsDrawMapFragSpirv);
            shader.code_size = dual ? sizeof(kGsDrawMapDualFragSpirv) : sizeof(kGsDrawMapFragSpirv);
            m_mapFragments[dual] = prepared::shader(device, &shader);
        }
    }
    m_depthFormat = SDL_GPUTextureSupportsFormat(device, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTURETYPE_2D,
                                                 SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET)
                        ? SDL_GPU_TEXTUREFORMAT_D32_FLOAT
                        : SDL_GPU_TEXTUREFORMAT_D24_UNORM;
    m_depthSampled = SDL_GPUTextureSupportsFormat(device, m_depthFormat, SDL_GPU_TEXTURETYPE_2D,
                                                  SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET |
                                                      SDL_GPU_TEXTUREUSAGE_SAMPLER);
    // A white texel for untextured draws: the shader ignores it, but a
    // sampler binding must be made.
    m_white = createTexture(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1u, 1u, error);
    if (!m_white)
        return false;
    static const Bytes white = std::make_shared<const std::vector<uint8_t>>(std::vector<uint8_t>{255, 255, 255, 255});
    m_uploads.push_back({m_white, 1u, 1u, white});
    // Dual-source blending, where a pipeline using it can be made (the
    // device's dualSrcBlend), as the GS backend has it.
    if (!noDualSource())
    {
        Material probe;
        probe.blending = true;
        probe.srcFactor = BlendFactor::SrcAlpha;
        probe.dstFactor = BlendFactor::InvSrcAlpha;
        m_dualSource = makeFragments(true) && meshPipeline(device, pipelineKey(probe, false, true));
        if (!m_dualSource)
            std::fprintf(stderr, "[native-pipeline] no dual-source blending: targets cut alpha at 0x80\n");
    }
    m_moved = movedAsked() && makeMoved(device);
    g_movedReady.store(m_moved, std::memory_order_release);
    m_meshFailed = false;
    return true;
}

bool Renderer::makeMoved(SDL_GPUDevice *device)
{
    static const struct
    {
        const void *code;
        size_t size;
    } kVertex[4] = {{nullptr, 0u},
                    {kNativeMeshBONESVertSpirv, sizeof(kNativeMeshBONESVertSpirv)},
                    {kNativeMeshSPHEREVertSpirv, sizeof(kNativeMeshSPHEREVertSpirv)},
                    {kNativeMeshBONESSPHEREVertSpirv, sizeof(kNativeMeshBONESSPHEREVertSpirv)}};
    Material scenery, blended;
    scenery.depthTest = Compare::GreaterEqual;
    scenery.depthWrite = true;
    blended.depthTest = Compare::GreaterEqual;
    blended.blending = true;
    blended.srcFactor = BlendFactor::SrcAlpha;
    blended.dstFactor = BlendFactor::InvSrcAlpha;
    for (uint32_t which = 1u; which < 4u; ++which)
    {
        SDL_GPUShaderCreateInfo info{};
        info.code = static_cast<const uint8_t *>(kVertex[which].code);
        info.code_size = kVertex[which].size;
        info.entrypoint = "main";
        info.format = SDL_GPU_SHADERFORMAT_SPIRV;
        info.stage = SDL_GPU_SHADERSTAGE_VERTEX;
        info.num_uniform_buffers = 1u;
        info.num_storage_buffers = which & 1u;
        if (!(m_movedVertex[which] = prepared::shader(device, &info)) ||
            !meshPipeline(device, pipelineKey(scenery, true, false) | which << 24) ||
            !meshPipeline(device, pipelineKey(blended, true, m_dualSource) | which << 24))
        {
            std::fprintf(stderr, "[native-pipeline] vertices are moved on the CPU: %s\n", SDL_GetError());
            return false;
        }
    }
    return true;
}

bool Renderer::usable(SDL_GPUDevice *device, std::string &error)
{
    const auto refuse = [&](std::string why) {
        error = std::move(why);
        m_uploads.clear(); // the white texel's, released below
        releaseMeshes(device);
        return false;
    };
    const char *none = std::getenv("DQ8_GFX_NO_NATIVE_PIPELINE");
    if (none && *none && *none != '0')
        return refuse("DQ8_GFX_NO_NATIVE_PIPELINE");
    if (std::string why; !ensureMeshes(device, why))
        return refuse(std::move(why));
    if (!SDL_GPUTextureSupportsFormat(device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_TEXTURETYPE_2D,
                                      SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER))
        return refuse("no RGBA8 colour targets");
    if (!SDL_GPUTextureSupportsFormat(device, m_depthFormat, SDL_GPU_TEXTURETYPE_2D,
                                      SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET))
        return refuse("no D32_FLOAT or D24_UNORM depth targets");
    // Without it the game's glow is lost (docs/NATIVE-PIPELINE.md), which
    // the GS emulation keeps. Turned off by the variable, it goes on: that
    // is to see the picture so.
    if (!m_dualSource && !noDualSource())
        return refuse("no dual-source blending");
    // The scenery's, with depth, and the 2D's, blended and without it: by
    // each fragment shader, as the draws take them.
    Material scenery, blended;
    scenery.depthTest = Compare::GreaterEqual;
    scenery.depthWrite = true;
    blended.blending = true;
    blended.srcFactor = BlendFactor::SrcAlpha;
    blended.dstFactor = BlendFactor::InvSrcAlpha;
    for (const bool solid : {false, true})
        for (uint32_t reads = 0u; reads < 3u; ++reads)
            if (!meshPipeline(device, pipelineKey(scenery, true, false, solid, reads)) ||
                !meshPipeline(device, pipelineKey(blended, false, m_dualSource, solid, reads)))
                return refuse(std::string("SDL_CreateGPUGraphicsPipeline(native mesh): ") + SDL_GetError());
    prepareAhead(device);
    return true;
}

SDL_GPUTexture *Renderer::targetTexture(SDL_GPUDevice *device, Id id, bool depth, uint32_t minW, uint32_t minH,
                                        bool &fresh, std::string &error)
{
    GpuTarget &t = m_gpuTargets[id];
    fresh = false;
    if (t.texture && t.width >= minW && t.height >= minH)
        return t.texture;
    const uint32_t width = std::max(t.width, minW), height = std::max(t.height, minH);
    if (t.texture)
        SDL_ReleaseGPUTexture(device, t.texture);
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = depth ? m_depthFormat : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage = depth ? (SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET |
                          (m_depthSampled ? SDL_GPU_TEXTUREUSAGE_SAMPLER : 0u))
                       : (SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
    info.width = width;
    info.height = height;
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    t.texture = SDL_CreateGPUTexture(device, &info);
    t.width = t.texture ? width : 0u;
    t.height = t.texture ? height : 0u;
    if (!t.texture)
        error = std::string("SDL_CreateGPUTexture(native target): ") + SDL_GetError();
    fresh = t.texture != nullptr;
    m_wholeAlpha.erase(id);
    return t.texture;
}

SDL_GPUSampler *Renderer::meshSampler(SDL_GPUDevice *device, uint32_t key)
{
    SDL_GPUSampler *&sampler = m_meshSamplers[key & 7u];
    if (sampler)
        return sampler;
    SDL_GPUSamplerCreateInfo info{};
    const bool linear = key & 1u;
    info.min_filter = linear ? SDL_GPU_FILTER_LINEAR : SDL_GPU_FILTER_NEAREST;
    info.mag_filter = info.min_filter;
    info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    info.address_mode_u = (key & 2u) ? SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE : SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    info.address_mode_v = (key & 4u) ? SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE : SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    sampler = SDL_CreateGPUSampler(device, &info);
    return sampler;
}

// Beside the GS's own list (sdlgpu_device.cpp): what this player's game has used, a key a line.
static const char *setupListPath()
{
    const char *value = std::getenv("DQ8_GFX_NATIVE_LIST");
    return value && *value ? value : "cache/native-setups.txt";
}

void Renderer::prepareAhead(SDL_GPUDevice *device)
{
    if (std::getenv("DQ8_GFX_NO_WARM_UP") || m_meshPipelines.running())
        return;
    std::vector<uint32_t> keys;
    {
        std::ifstream in(setupListPath());
        for (std::string line; std::getline(in, line);)
            if (const uint32_t key = uint32_t(std::strtoul(line.c_str(), nullptr, 16)); key != 0u && (key & ~(3u << 24)) < 1u << 23 && m_listedSetups.insert(key).second)
                if (key < 1u << 23 || m_moved)
                    keys.push_back(key);
    }
    static constexpr uint32_t kSetups[] = {
#include "mesh_setups.inc"
    };
    for (const uint32_t key : kSetups)
        if ((m_dualSource || !((key >> 19) & 1u)) && (key < 1u << 23 || m_moved) && !m_listedSetups.count(key))
            keys.push_back(key);
    // The map's take the longest by far: the first ones begun.
    std::stable_partition(keys.begin(), keys.end(), [](uint32_t key) { return ((key >> 21) & 3u) == kReadsMap; });
    m_meshPipelines.start([this, device](const uint32_t &key, bool ahead) { return makeMeshPipeline(device, key, ahead); },
                          keys, prepared::aheadThreads());
    prepareSurface(device);
    prepareMirror(device);
    // Small ones, made here: by the time a place comes up they would be made in the middle of a frame.
    grassReady(device);
    lifeReady(device);
}

// Null: refused, or the map's and still being prepared; the draw is left out.
SDL_GPUGraphicsPipeline *Renderer::meshPipeline(SDL_GPUDevice *device, uint32_t key)
{
    SDL_GPUGraphicsPipeline *made = nullptr;
    const bool ready = ((key >> 21) & 3u) == kReadsMap && m_meshPipelines.running() && m_meshPipelines.poll(key, made);
    if (!ready && ((key >> 21) & 3u) == kReadsMap && m_meshPipelines.running())
        return nullptr;
    if (!made)
        made = m_meshPipelines.get(key, [&](const uint32_t &wanted, bool ahead) { return makeMeshPipeline(device, wanted, ahead); });
    if (made && m_meshPipelines.running() && m_listedSetups.insert(key).second)
        if (std::ofstream out(setupListPath(), std::ios::app); out)
            out << std::hex << key << '\n';
    return made;
}

SDL_GPUGraphicsPipeline *Renderer::makeMeshPipeline(SDL_GPUDevice *device, uint32_t key, bool ahead)
{
    const Compare depthTest = static_cast<Compare>(key & 7u);
    const bool depthWrite = (key >> 3) & 1u;
    const bool attached = (key >> 9) & 1u;
    const bool depth = ((key >> 4) & 1u) && attached;

    SDL_GPUColorTargetDescription color{};
    color.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    SDL_GPUColorTargetBlendState &b = color.blend_state;
    b.enable_color_write_mask = true;
    b.color_write_mask = static_cast<SDL_GPUColorComponentFlags>((key >> 5) & 0xFu);
    b.enable_blend = (key >> 10) & 1u;
    const bool dualSource = (key >> 19) & 1u;
    b.src_color_blendfactor = blendFactor(static_cast<BlendFactor>((key >> 11) & 7u), dualSource);
    b.dst_color_blendfactor = blendFactor(static_cast<BlendFactor>((key >> 14) & 7u), dualSource);
    const BlendOp op = static_cast<BlendOp>((key >> 17) & 3u);
    b.color_blend_op = op == BlendOp::Subtract          ? SDL_GPU_BLENDOP_SUBTRACT
                       : op == BlendOp::ReverseSubtract ? SDL_GPU_BLENDOP_REVERSE_SUBTRACT
                                                        : SDL_GPU_BLENDOP_ADD;
    // The stored alpha is the source's, as the game's blend leaves it.
    b.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    b.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
    b.alpha_blend_op = SDL_GPU_BLENDOP_ADD;

    const uint32_t moved = (key >> 24) & 3u; // by bones (1), uvs from the normal (2)
    SDL_GPUVertexBufferDescription buffers[2]{};
    buffers[0].slot = 0u;
    buffers[0].pitch = sizeof(GpuVertex);
    buffers[0].input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    buffers[1] = buffers[0];
    buffers[1].slot = 1u;
    buffers[1].pitch = sizeof(VertexBones);
    SDL_GPUVertexAttribute attributes[7]{};
    uint32_t used = 4u;
    if (moved & 1u)
    {
        attributes[used++] = {4u, 1u, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4, offsetof(VertexBones, at)};
        attributes[used++] = {5u, 1u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(VertexBones, weight)};
    }
    if (moved & 2u)
        attributes[used++] = {6u, 1u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(VertexBones, normal)};
    attributes[0] = {0u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(GpuVertex, position)};
    attributes[1] = {1u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(GpuVertex, uv)};
    attributes[2] = {2u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(GpuVertex, color)};
    attributes[3] = {3u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT, offsetof(GpuVertex, fog)};

    const uint32_t reads = (key >> 21) & 3u;
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = reads == kReadsMap ? m_mapVertex : moved ? m_movedVertex[moved] : m_meshVertex;
    info.fragment_shader =
        reads == kReadsMap ? m_mapFragments[dualSource] : m_meshFragments[dualSource][(key >> 20) & 1u][reads];
    info.vertex_input_state.vertex_buffer_descriptions = buffers;
    info.vertex_input_state.num_vertex_buffers = moved ? 2u : 1u;
    info.vertex_input_state.vertex_attributes = attributes;
    info.vertex_input_state.num_vertex_attributes = used;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE; // the producer's indices are already culled
    // Clamped, not clipped, at the far plane: the game's sky sits past it.
    info.rasterizer_state.enable_depth_clip = false;
    info.depth_stencil_state.enable_depth_test = depth;
    info.depth_stencil_state.enable_depth_write = depth && depthWrite;
    info.depth_stencil_state.compare_op = compareOp(depthTest);
    info.target_info.color_target_descriptions = &color;
    info.target_info.num_color_targets = 1u;
    info.target_info.has_depth_stencil_target = attached;
    info.target_info.depth_stencil_format = attached ? m_depthFormat : SDL_GPU_TEXTUREFORMAT_INVALID;
    SDL_GPUGraphicsPipeline *pipeline =
        info.vertex_shader && info.fragment_shader ? prepared::pipeline(device, &info, reads == kReadsMap ? "map" : "mesh", key, ahead) : nullptr;
    if (!pipeline)
        std::fprintf(stderr, "[native-pipeline] mesh pipeline %x refused: %s\n", key, SDL_GetError());
    return pipeline;
}

// Rounder Shapes: into how many parts a kept run's edges are cut, by the first draw of it.
int Renderer::partsOf(const MeshDraw &d) const
{
    if (m_look.rounder <= 0 || !d.hasModel)
        return 1;
    if (d.palette)
        return logic::peopleParts(m_look.rounder);
    if (!d.scenery || d.sphere)
        return 1;
    // Water has its waves, and cards of leaves are flat for good.
    const auto picture = m_images.find(d.material.texture);
    const uint8_t kind = picture != m_images.end() ? picture->second.kind : uint8_t(logic::kKindNone);
    if (kind == logic::kKindWater || kind == logic::kKindGrass || kind == logic::kKindSand)
        return 1;
    return logic::worldParts(m_look.rounder);
}

// The new corners of this frame's new runs, on a few threads: a new place brings hundreds.
void Renderer::roundNew(std::vector<logic::Rounded> &out)
{
    static const bool log = std::getenv("RG_ROUND_LOG") != nullptr;
    const auto began = std::chrono::steady_clock::now();
    std::vector<std::pair<const MeshDraw *, size_t>> work;
    for (size_t i = 0; i < m_keptNew.size(); ++i)
        if (m_keptNew[i]->vertices.size() > 2u)
            for (const MeshDraw &d : m_frameMeshes)
                if (d.kept.get() == m_keptNew[i])
                {
                    work.push_back({&d, i});
                    break;
                }
    // The runs drawn, once each, by who or what they belong to.
    std::vector<const MeshDraw *> all;
    {
        std::unordered_set<uint64_t> seen;
        for (const MeshDraw &d : m_frameMeshes)
            if (d.kept && !work.empty() && d.hasModel && seen.insert(d.kept->id).second)
                all.push_back(&d);
    }
    const auto together = [](const MeshDraw &a, const MeshDraw &b) {
        return a.palette || b.palette ? a.palette == b.palette : std::memcmp(a.model, b.model, sizeof(a.model)) == 0;
    };
    const auto one = [&](const MeshDraw &d, size_t i) {
        logic::RoundWish wish;
        wish.parts = m_keptParts.at(d.kept->id);
        if (wish.parts < 2)
        {
            out[i] = logic::roundOff(*d.kept, d.strip, wish);
            return;
        }
        logic::rounding::V3 least{1.0e30f, 1.0e30f, 1.0e30f}, most{-1.0e30f, -1.0e30f, -1.0e30f};
        for (const Vertex &v : d.kept->vertices)
            for (int k = 0; k < 3; ++k)
            {
                least[k] = std::min(least[k], v.position[k]);
                most[k] = std::max(most[k], v.position[k]);
            }
        const float wide = std::max({most[0] - least[0], most[1] - least[1], most[2] - least[2]});
        if (!d.palette)
        {
            // World up in the run's space, and 12 cm in its units.
            float size = 0.0f;
            for (int k = 0; k < 3; ++k)
            {
                wish.up[k] = d.model[k * 4 + 1];
                size += wish.up[k] * wish.up[k];
            }
            size = std::sqrt(std::max(size, 1.0e-12f));
            for (float &x : wish.up)
                x /= size;
            wish.scenery = true;
            wish.most = 2.4f / size;
        }
        // All of a ball that reaches in, too.
        const float more = std::max(0.02f * wide, wish.scenery ? logic::kBall * wish.most : 0.0f);
        for (int k = 0; k < 3; ++k)
        {
            least[k] -= more;
            most[k] += more;
        }
        logic::RoundNear near;
        for (const MeshDraw *other : all)
            if (together(d, *other) && logic::placed(*other->kept))
                near.add(*other->kept, other->strip, least, most);
        near.ready(1.5f * wide / std::sqrt(float(d.kept->vertices.size())));
        wish.near = &near;
        out[i] = logic::roundOff(*d.kept, d.strip, wish);
    };
    std::atomic<size_t> next{0u};
    const auto run = [&] {
        for (size_t at; (at = next.fetch_add(1u)) < work.size();)
            one(*work[at].first, work[at].second);
    };
    size_t corners = 0u;
    for (const auto &[d, i] : work)
        corners += m_keptNew[i]->vertices.size();
    std::vector<std::thread> helpers;
    if (corners > 6000u)
        for (int t = 0; t < 3; ++t)
            helpers.emplace_back(run);
    run();
    for (std::thread &t : helpers)
        t.join();
    if (log && !work.empty())
    {
        uint32_t curved = 0u, edges = 0u, people = 0u;
        for (const auto &[d, i] : work)
        {
            curved += out[i].curved;
            edges += out[i].edges;
            people += d->palette != nullptr;
        }
        std::fprintf(stderr, "[round] %zu runs (%u of people), %zu corners, %u of %u edges bend, %.2f ms\n", work.size(), people, corners,
                     curved, edges, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count());
    }
}

bool Renderer::uploadMeshes(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, std::string &error)
{
    m_firstIndex.clear();
    m_firstVertex.clear();
    m_maxAlpha.clear();
    m_minAlpha.clear();
    m_drawn.clear();
    if (const int wanted = m_look.rounder * 2 + (m_look.detail > 0); m_roundedAt != wanted)
    {
        // Every kept run made anew, with its new corners and ways or without.
        m_roundedAt = wanted;
        m_keptWays.clear();
        m_keptAt.clear();
        m_keptParts.clear();
        m_keptUsed = m_keptCapacity; // into another buffer: this one is still read
    }
    uint64_t vertices = 0u, indices = 0u;
    for (const MeshDraw &d : m_frameMeshes)
    {
        m_firstIndex.push_back(static_cast<uint32_t>(indices));
        m_firstVertex.push_back(static_cast<uint32_t>(vertices));
        vertices += d.vertices.size();
        indices += d.indices.size() + d.away.size();
    }
    if (indices == 0u)
        return true;
    // Where the kept vertices are, or go: those not on the GPU yet after the
    // last ones; all of this frame's from the start again when they do not
    // fit, in a larger buffer when the frame's alone do not.
    uint32_t keptFirst = 0u;
    bool keptOver = false;
    for (;;)
    {
        m_keptBase.clear();
        m_keptNew.clear();
        keptFirst = m_keptUsed;
        uint64_t used = m_keptUsed;
        for (const MeshDraw &d : m_frameMeshes)
        {
            uint32_t at = 0u;
            if (d.kept)
            {
                const auto [it, added] = m_keptAt.try_emplace(d.kept->id, static_cast<uint32_t>(used));
                if (added)
                {
                    const int parts = m_keptParts[d.kept->id] = partsOf(d);
                    used += d.kept->vertices.size() + logic::roundedMore(uint32_t(d.kept->vertices.size()), parts);
                    m_keptNew.push_back(d.kept.get());
                }
                at = it->second;
            }
            m_keptBase.push_back(at);
        }
        if (used <= m_keptCapacity)
        {
            m_keptUsed = static_cast<uint32_t>(used);
            break;
        }
        const bool alone = keptFirst == 0u;
        m_keptAt.clear();
        m_keptParts.clear();
        m_keptWays.clear();
        m_keptUsed = 0u;
        keptOver = true;
        if (alone)
        {
            const uint64_t needed = std::max<uint64_t>(used, kKeptVertices) * sizeof(GpuVertex);
            if (needed > (1ull << 30))
            {
                error = "native meshes: a frame over 1 GiB of kept vertices";
                return false;
            }
            uint32_t bytes = m_keptCapacity * uint32_t(sizeof(GpuVertex));
            m_keptCapacity = 0u;
            if (!growBuffer(device, m_keptBuffer, bytes, static_cast<uint32_t>(needed), SDL_GPU_BUFFERUSAGE_VERTEX,
                            error))
                return false;
            m_keptCapacity = bytes / uint32_t(sizeof(GpuVertex));
            if (m_moved && !growBuffer(device, m_keptBones, m_keptBonesCapacity, m_keptCapacity * uint32_t(sizeof(VertexBones)),
                            SDL_GPU_BUFFERUSAGE_VERTEX, error))
            {
                m_keptCapacity = 0u;
                return false;
            }
        }
    }
    // A kept draw's own first vertex is in the kept buffer.
    for (size_t n = 0; n < m_frameMeshes.size(); ++n)
        if (m_frameMeshes[n].kept)
            m_firstVertex[n] = m_keptBase[n] + m_frameMeshes[n].ownFirst;
    // What is not uploaded after all is not on the GPU.
    const auto forgetKept = [&] {
        m_keptAt.clear();
        m_keptUsed = 0u;
        return false;
    };
    const uint64_t keptBytes = uint64_t(m_keptUsed - keptFirst) * sizeof(GpuVertex);
    const uint64_t bonesBytes = m_moved ? uint64_t(m_keptUsed - keptFirst) * sizeof(VertexBones) : 0u;
    // The palettes, one for the draws in a row that share it.
    m_paletteAt.clear();
    thread_local std::vector<const BonePalette *> palettes;
    palettes.clear();
    for (const MeshDraw &d : m_frameMeshes)
    {
        if (d.palette && (palettes.empty() || palettes.back() != d.palette.get()))
            palettes.push_back(d.palette.get());
        m_paletteAt.push_back(d.palette ? uint32_t(palettes.size() - 1u) * uint32_t(std::size(d.palette->rows)) : 0u);
    }
    const uint64_t paletteBytes = palettes.size() * sizeof(BonePalette);
    if (paletteBytes != 0u && !growBuffer(device, m_paletteBuffer, m_paletteCapacity, uint32_t(paletteBytes),
                                          SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ, error))
        return forgetKept();
    // The rounded draws' indices, behind all the others.
    uint64_t rounded = 0u;
    for (size_t n = 0; n < m_frameMeshes.size(); ++n)
    {
        const MeshDraw &d = m_frameMeshes[n];
        const uint32_t count = uint32_t(d.indices.size()), away = uint32_t(d.away.size());
        const auto parts = d.kept && m_look.rounder > 0 ? m_keptParts.find(d.kept->id) : m_keptParts.end();
        if (const uint32_t many = parts != m_keptParts.end() ? uint32_t(parts->second * parts->second) : 1u; many > 1u)
        {
            m_drawn.push_back({uint32_t(indices + rounded), count * many, (count + away) * many});
            rounded += uint64_t(count + away) * many;
        }
        else
            m_drawn.push_back({m_firstIndex[n], count, count + away});
    }
    const uint64_t vertexBytes = vertices * sizeof(GpuVertex), indexBytes = (indices + rounded) * sizeof(uint32_t);
    if (vertexBytes + indexBytes + keptBytes + bonesBytes + paletteBytes > (1ull << 31))
    {
        error = "native meshes: a frame over 2 GiB of vertices";
        return forgetKept();
    }
    if (!growBuffer(device, m_vertexBuffer, m_vertexCapacity, static_cast<uint32_t>(std::max<uint64_t>(vertexBytes, 1u)),
                    SDL_GPU_BUFFERUSAGE_VERTEX, error) ||
        !growBuffer(device, m_indexBuffer, m_indexCapacity, static_cast<uint32_t>(indexBytes),
                    SDL_GPU_BUFFERUSAGE_INDEX, error))
        return forgetKept();
    const uint32_t total = static_cast<uint32_t>(vertexBytes + indexBytes + keptBytes + bonesBytes + paletteBytes);
    if (!m_meshTransfer || m_transferCapacity < total)
    {
        if (m_meshTransfer)
            SDL_ReleaseGPUTransferBuffer(device, m_meshTransfer);
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = std::max(total, m_transferCapacity * 2u);
        m_meshTransfer = SDL_CreateGPUTransferBuffer(device, &info);
        m_transferCapacity = m_meshTransfer ? info.size : 0u;
        if (!m_meshTransfer)
        {
            error = std::string("SDL_CreateGPUTransferBuffer(native meshes): ") + SDL_GetError();
            return forgetKept();
        }
    }
    thread_local std::vector<logic::Rounded> round;
    round.assign(m_keptNew.size(), {});
    if (m_look.rounder > 0 || m_look.detail > 0)
        roundNew(round);
    // As many new corners as there is room for, whatever became of them.
    for (size_t i = 0; i < m_keptNew.size(); ++i)
        m_keptNew[i]->bends.is.store(round[i].curved > 0u, std::memory_order_relaxed);
    for (size_t i = 0; i < m_keptNew.size(); ++i)
        round[i].vertices.resize(logic::roundedMore(uint32_t(m_keptNew[i]->vertices.size()), m_keptParts[m_keptNew[i]->id]));
    for (const MeshDraw &d : m_frameMeshes)
        if (d.cutFrom && (m_look.rounder > 0 || m_look.detail > 0) && m_keptWays.count(d.cutFrom->id) == 0u && m_keptAt.count(d.cutFrom->id) == 0u)
        {
            // Never seen whole yet: its ways alone.
            logic::RoundWish wish;
            wish.parts = 1;
            m_keptWays[d.cutFrom->id] = logic::roundOff(*d.cutFrom, d.strip, wish).ways;
        }
    auto *mapped = static_cast<uint8_t *>(SDL_MapGPUTransferBuffer(device, m_meshTransfer, true));
    if (!mapped)
    {
        error = std::string("SDL_MapGPUTransferBuffer(native meshes): ") + SDL_GetError();
        return forgetKept();
    }
    auto *v = reinterpret_cast<GpuVertex *>(mapped);
    auto *ix = reinterpret_cast<uint32_t *>(mapped + vertexBytes);
    uint32_t base = 0u; // the draw's first vertex in the buffer
    size_t mesh = 0u;
    for (const MeshDraw &d : m_frameMeshes)
    {
        float maxAlpha = d.kept ? d.keptMaxAlpha : 0.0f, minAlpha = d.kept ? d.keptMinAlpha : 255.0f;
        for (const Vertex &in : d.vertices)
        {
            maxAlpha = std::max(maxAlpha, in.color[3]);
            minAlpha = std::min(minAlpha, in.color[3]);
        }
        // The draw's vertices in one copy, read back while still in the
        // cache; the mapped memory may be write-combined, best written in
        // long runs.
        const auto ways = d.cutFrom ? m_keptWays.find(d.cutFrom->id) : m_keptWays.end();
        if (ways != m_keptWays.end() && d.cutCopied + d.cutOf.size() == d.vertices.size() && ways->second.size() >= d.cutFirst + d.cutCopied)
        {
            thread_local std::vector<Vertex> with;
            with = d.vertices;
            const uint32_t *way = ways->second.data() + d.cutFirst;
            for (size_t i = 0; i < with.size(); ++i)
            {
                uint32_t packed = 0u;
                if (i < d.cutCopied)
                    packed = way[i];
                else if (const uint32_t k = d.cutOf[i - d.cutCopied]; k >= 2u && k < d.cutCopied)
                {
                    const Vertex *const corners[3] = {&with[k - 2u], &with[k - 1u], &with[k]};
                    const uint32_t of[3] = {way[k - 2u], way[k - 1u], way[k]};
                    packed = logic::wayWithin(with[i].position, corners, of);
                }
                std::memcpy(&with[i].fog, &packed, 4u);
            }
            std::memcpy(v, with.data(), with.size() * sizeof(GpuVertex));
        }
        else if (!d.vertices.empty())
            std::memcpy(v, d.vertices.data(), d.vertices.size() * sizeof(GpuVertex));
        v += d.vertices.size();
        m_maxAlpha.push_back(vertexAlpha(maxAlpha));
        m_minAlpha.push_back(vertexAlpha(minAlpha));
        // Indices into the whole buffer, its first vertex added: every draw
        // is drawn from vertex 0, so draws in a row can be one call
        // (drawMeshes).
        const uint32_t *from = d.indices.data();
        const uint32_t first = d.kept ? m_keptBase[mesh] : base;
        ++mesh;
        for (size_t i = 0, n = d.indices.size(); i < n; ++i)
            ix[i] = from[i] + first;
        ix += d.indices.size();
        from = d.away.data(); // straight after the draw's own
        for (size_t i = 0, n = d.away.size(); i < n; ++i)
            ix[i] = from[i] + first;
        ix += d.away.size();
        base += static_cast<uint32_t>(d.vertices.size());
    }
    for (size_t n = 0; n < m_frameMeshes.size(); ++n)
    {
        const MeshDraw &d = m_frameMeshes[n];
        if (m_drawn[n].first < indices || m_drawn[n].all == 0u)
            continue;
        const int parts = m_keptParts[d.kept->id];
        const uint32_t own = uint32_t(d.kept->vertices.size());
        for (const std::vector<uint32_t> *of : {&d.indices, &d.away})
            for (size_t i = 0; i + 3u <= of->size(); i += 3u)
            {
                const uint32_t wrote = logic::roundedTriangle((*of)[i], (*of)[i + 1u], (*of)[i + 2u], parts, own, m_keptBase[n], ix);
                ix += wrote;
                for (uint32_t w = wrote; w < uint32_t(parts * parts) * 3u; ++w)
                    *ix++ = m_keptBase[n]; // nothing: as many for each
            }
    }
    uint8_t *k = mapped + vertexBytes + indexBytes;
    for (size_t i = 0; i < m_keptNew.size(); ++i)
    {
        size_t corner = 0u;
        for (const std::vector<Vertex> *of : {&m_keptNew[i]->vertices, &std::as_const(round[i].vertices)})
        {
            // The ways stand where a window's draw has its fog, which these do not read.
            thread_local std::vector<Vertex> with;
            with = *of;
            for (Vertex &v : with)
            {
                const uint32_t packed = corner < round[i].ways.size() ? round[i].ways[corner] : 0u;
                std::memcpy(&v.fog, &packed, 4u);
                ++corner;
            }
            std::memcpy(k, with.data(), with.size() * sizeof(GpuVertex));
            k += with.size() * sizeof(GpuVertex);
        }
        if (round[i].ways.size() >= m_keptNew[i]->vertices.size())
        {
            round[i].ways.resize(m_keptNew[i]->vertices.size());
            m_keptWays[m_keptNew[i]->id] = std::move(round[i].ways);
        }
    }
    for (size_t i = 0; i < m_keptNew.size() && m_moved; ++i)
        for (const auto &[bones, corners] : {std::pair(&m_keptNew[i]->bones, m_keptNew[i]->vertices.size()),
                                             std::pair(&std::as_const(round[i].bones), round[i].vertices.size())})
        {
            const size_t bytes = corners * sizeof(VertexBones);
            if (bones->size() == corners)
                std::memcpy(k, bones->data(), bytes);
            else
                std::memset(k, 0, bytes);
            k += bytes;
        }
    for (const BonePalette *palette : palettes)
    {
        std::memcpy(k, palette, sizeof(BonePalette));
        k += sizeof(BonePalette);
    }
    SDL_UnmapGPUTransferBuffer(device, m_meshTransfer);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTransferBufferLocation source{m_meshTransfer, 0u};
    SDL_GPUBufferRegion destination{m_vertexBuffer, 0u, static_cast<uint32_t>(vertexBytes)};
    if (vertexBytes != 0u)
        SDL_UploadToGPUBuffer(copy, &source, &destination, true);
    source.offset = static_cast<uint32_t>(vertexBytes);
    destination = {m_indexBuffer, 0u, static_cast<uint32_t>(indexBytes)};
    SDL_UploadToGPUBuffer(copy, &source, &destination, true);
    if (keptBytes != 0u)
    {
        // Past what earlier frames read, in the same buffer; started over,
        // another one behind it, which those frames do not read.
        source.offset = static_cast<uint32_t>(vertexBytes + indexBytes);
        destination = {m_keptBuffer, keptFirst * uint32_t(sizeof(GpuVertex)), static_cast<uint32_t>(keptBytes)};
        SDL_UploadToGPUBuffer(copy, &source, &destination, keptOver);
    }
    if (bonesBytes != 0u)
    {
        source.offset = static_cast<uint32_t>(vertexBytes + indexBytes + keptBytes);
        destination = {m_keptBones, keptFirst * uint32_t(sizeof(VertexBones)), static_cast<uint32_t>(bonesBytes)};
        SDL_UploadToGPUBuffer(copy, &source, &destination, keptOver);
    }
    if (paletteBytes != 0u)
    {
        source.offset = static_cast<uint32_t>(vertexBytes + indexBytes + keptBytes + bonesBytes);
        destination = {m_paletteBuffer, 0u, static_cast<uint32_t>(paletteBytes)};
        SDL_UploadToGPUBuffer(copy, &source, &destination, true);
    }
    SDL_EndGPUCopyPass(copy);
    return true;
}

void Renderer::drawMeshes(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, SDL_GPURenderPass *pass,
                          size_t first, size_t last, Id target, bool depthAttached, float targetW, float targetH,
                          uint32_t scale, SDL_GPUTexture *copy, uint32_t copyW, uint32_t copyH)
{
    if (!m_vertexBuffer || !m_indexBuffer)
        return;
    SDL_GPUBuffer *vertexBuffer = nullptr; // the one bound
    const SDL_GPUBufferBinding indexBinding{m_indexBuffer, 0u};
    SDL_BindGPUIndexBuffer(pass, &indexBinding, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    bool bonesBound = false, paletteBound = false;
    SDL_GPUGraphicsPipeline *bound = nullptr;
    std::string timed; // the last label
    // A call is held back until the next one: one with the same state whose
    // indices come right after its own is drawn by it (sameState). With the
    // GPU timed, a label goes between calls: each is sent at once.
    const bool join = joinDraws() && !gpuTimes();
    DrawCall held;
    bool holding = false;
    const auto send = [&](const DrawCall &c) {
        if (c.vertexBuffer != vertexBuffer)
        {
            const SDL_GPUBufferBinding vertexBinding{vertexBuffer = c.vertexBuffer, 0u};
            SDL_BindGPUVertexBuffers(pass, 0, &vertexBinding, 1);
        }
        if (c.bones && !paletteBound)
        {
            SDL_BindGPUVertexStorageBuffers(pass, 0, &m_paletteBuffer, 1);
            paletteBound = true;
        }
        if ((c.bones || c.sphere) && !bonesBound)
        {
            const SDL_GPUBufferBinding bonesBinding{m_keptBones, 0u};
            SDL_BindGPUVertexBuffers(pass, 1, &bonesBinding, 1);
            bonesBound = true;
        }
        if (c.blendConstant)
            SDL_SetGPUBlendConstants(pass, SDL_FColor{c.blendFactor, c.blendFactor, c.blendFactor, c.blendFactor});
        SDL_PushGPUVertexUniformData(commands, 0, &c.du, sizeof(c.du));
        SDL_BindGPUFragmentSamplers(pass, 0, c.bindings, 3);
        SDL_SetGPUScissor(pass, &c.scissor);
        if (c.pipeline != bound)
        {
            SDL_BindGPUGraphicsPipeline(pass, c.pipeline);
            bound = c.pipeline;
        }
        if (c.mapBytes != 0u)
            SDL_PushGPUFragmentUniformData(commands, 0, c.map.data(), c.mapBytes);
        else
            SDL_PushGPUFragmentUniformData(commands, 0, &c.mu, sizeof(c.mu));
        SDL_DrawGPUIndexedPrimitives(pass, c.count, 1, c.firstIndex, 0, 0);
        ++m_meshCounts.calls;
    };
    const auto queueCall = [&](const DrawCall &c) {
        if (holding && held.firstIndex + held.count == c.firstIndex && sameState(held, c))
        {
            held.count += c.count;
            ++m_meshCounts.joined;
            return;
        }
        if (holding)
            send(held);
        held = c;
        holding = join;
        if (!join)
            send(held);
    };
    for (size_t n = first; n < last; ++n)
    {
        const MeshDraw &d = m_frameMeshes[n];
        // All of it facing away from the camera: nothing to draw, but the water may see its front
        // (drawMirror), so how it looks is worked out and recorded all the same.
        if (d.indices.empty() &&
            !(m_look.mirrorView && m_recordSurface && !d.away.empty() && d.hasModel && d.material.depthWrite && target == m_sceneTarget))
            continue;
        const Camera *camera = nullptr;
        if (const auto it = m_cameras.find(d.camera); d.camera != 0u && it != m_cameras.end())
            camera = &it->second;
        const Material &m = d.material;
        // A 3D draw needs its camera; a window-space one only to map its
        // depth when it tests it. One that only writes depth (test ALWAYS:
        // a clear or the menus' text, with no 3D drawn yet) does without.
        if (d.hasModel ? !camera : (m.depthTest != Compare::Always && !camera))
        {
            ++m_meshCounts.noCamera;
            continue;
        }
        MaterialUniforms mu{};
        mu.texa[0] = m.fixedTextureAlpha;
        mu.texa[1] = m.alphaZeroOnBlack ? 1.0f : 0.0f;
        SDL_GPUTexture *image = m_white, *palette = m_white, *destination = m_white;
        float ownW = 1.0f, ownH = 1.0f;
        uint32_t larger = 1u; // a larger picture's texels to each of the game's, a side
        SDL_GPUSampler *smoothly = nullptr; // with its smaller copies: their sampler
        uint32_t plainMode[2] = {}, plainTaps = 0u;
        // The player's filtering: smooth on all that is the scene's, whatever
        // the game asks, and more taps where an opaque surface is seen aslant.
        const bool texelUvs = !d.hasModel && m.textureWidth == 1u;
        bool linear = m.linear || (m_look.smoothTextures && m.texture != 0u &&
                                   (!texelUvs || m.depthTest != Compare::Always));
        if (m.texture != 0u && !texelUvs && !m.blending && linear)
            mu.alpha[3] = float(m_look.anisotropicTaps);
        uint32_t texelAlpha = 0x80u; // the largest the texture has, or a target that does not store it whole
        uint32_t texelLeast = 0u;    // and the smallest
        const bool sourceWhole = m.sourceTarget != 0u && storesWholeAlpha(m.sourceTarget);
        if (sourceWhole)
            texelAlpha = 0xFFu;
        mu.alpha[0] = sourceWhole ? 255.0f : 128.0f;
        // A map in its redrawn look: its own shader, which needs the picture's
        // alpha whole (its icons' mark).
        bool panel = false;
        const bool map = m_look.maps && sourceWhole && texelUvs && m.sourceTarget != target && markedMap(d, panel);
        MapUniforms mapped{};
        if (m.sourceTarget != 0u)
        {
            // A target drawn earlier this frame (or kept from before), read
            // in game pixels: its texture may be larger and is upscaled.
            const float s = float(std::max(scale, 1u));
            if (m.sourceTarget == target)
            {
                // The copy drawFrame took just before (only the run's
                // first draw is given one).
                if (!copy || n != first)
                {
                    ++m_meshCounts.feedback;
                    continue;
                }
                image = palette = copy;
                ownW = float(copyW) / s;
                ownH = float(copyH) / s;
            }
            else if (m.sourceTarget == m_sceneTarget)
            {
                image = palette = m_scene;
                ownW = float(m_sceneWidth) / s;
                ownH = float(m_sceneHeight) / s;
            }
            else
            {
                const auto it = m_gpuTargets.find(m.sourceTarget);
                if (it == m_gpuTargets.end() || !it->second.texture)
                {
                    ++m_meshCounts.sourceNotDrawn;
                    continue;
                }
                image = palette = it->second.texture;
                ownW = float(it->second.width) / s;
                ownH = float(it->second.height) / s;
            }
            mu.mode[0] = 3u;
            mu.mode[1] = static_cast<uint32_t>(m.function);
            mu.mode[2] = m.textureAlpha ? 1u : 0u;
            ++m_meshCounts.fromTarget;
            if (map)
                mapUniforms(d, panel, ownW, ownH, std::max(scale, 1u), mapped);
        }
        else if (m.texture != 0u)
        {
            auto it = m_images.find(m.texture);
            if (it != m_images.end())
                it->second.lastDrawn = m_meshCounts.frames;
            if (m.larger != 0u)
                if (const auto picture = m_images.find(m.larger); picture != m_images.end())
                {
                    it = picture;
                    it->second.lastDrawn = m_meshCounts.frames;
                    linear = !m.largerNearest;
                }
            if (it == m_images.end())
            {
                ++m_meshCounts.noTexture;
                continue;
            }
            const Image &img = it->second;
            image = palette = img.texture;
            larger = img.scale;
            ownW = float(img.width) / float(larger);
            ownH = float(img.height) / float(larger);
            texelAlpha = img.maxAlpha;
            texelLeast = img.minAlpha;
            mu.mode[0] = 1u;
            mu.mode[3] = larger > 1u ? larger : 0u;
            if (img.format == PixelFormat::Index8)
            {
                const auto p = m_palettes.find(m.palette ? m.palette : img.palette);
                if (p == m_palettes.end())
                {
                    ++m_meshCounts.noTexture;
                    continue;
                }
                palette = p->second.texture;
                texelAlpha = p->second.maxAlpha;
                texelLeast = p->second.minAlpha;
                mu.mode[0] = 2u;
                mu.mode[3] = p->second.width;
            }
            // Its colours looked up, with smaller copies for what is far (mip_logic.h): the GPU's
            // own filtering then, one read for the shader's many. Made before the next frame; a
            // region of a sheet and what the shader takes texel by texel stay as they are.
            if (m_look.mipmaps && d.hasModel && linear && larger == 1u && m.wrapU < 2u && m.wrapV < 2u &&
                m.fixedTextureAlpha < 0 && m.shuffle == ChannelShuffle::None && m.destinationAlphaTest < 0 && img.texels &&
                img.width >= 16u && img.height >= 16u)
            {
                const uint64_t key = smallerKey(m.texture, img.format != PixelFormat::Index8 ? 0u : m.palette ? m.palette : img.palette);
                auto copies = m_smaller.find(key);
                if (copies == m_smaller.end())
                {
                    if (const auto made = m_smallerOf.find(m.texture); made == m_smallerOf.end() || made->second < logic::kMostPalettes)
                    {
                        copies = m_smaller.emplace(key, Smaller{}).first;
                        if (m.textureAlpha && m.alphaFail == AlphaFail::Nothing)
                            copies->second.least = m.alphaTest == Compare::GreaterEqual ? m.alphaRef
                                                   : m.alphaTest == Compare::Greater    ? m.alphaRef + 1u
                                                                                        : 0u;
                        m_smallerAsked.push_back(key);
                    }
                }
                if (copies != m_smaller.end())
                {
                    copies->second.lastDrawn = m_meshCounts.frames;
                    if (copies->second.texture &&
                        (smoothly = smallerSampler(device, m.clampU, m.clampV, std::max(m_look.anisotropicTaps, 1u))))
                    {
                        plainMode[0] = std::exchange(mu.mode[0], 1u);
                        plainMode[1] = std::exchange(mu.mode[3], 0u);
                        plainTaps = uint32_t(std::exchange(mu.alpha[3], 1.0f));
                        image = copies->second.texture;
                        palette = m_white;
                    }
                }
            }
            mu.mode[1] = static_cast<uint32_t>(m.function);
            mu.mode[2] = m.textureAlpha ? 1u : 0u;
        }
        if (m.fixedTextureAlpha >= 0)
        {
            texelAlpha = static_cast<uint32_t>(m.fixedTextureAlpha);
            texelLeast = m.alphaZeroOnBlack ? 0u : texelAlpha;
        }
        if (m.destinationAlphaTest >= 0)
        {
            // The target's alpha, from the copy, at the pixel.
            if (!copy || n != first)
            {
                ++m_meshCounts.feedback;
                continue;
            }
            destination = copy;
            mu.texa[2] = 1.0f + float(m.destinationAlphaTest);
            mu.texa[3] = storesWholeAlpha(target) ? 0.5f : 0.999f; // 0x80, between two of its steps
            ++m_meshCounts.destinationAlpha;
        }
        // The source alpha's bounds. Where no pixel can fail the alpha test,
        // the shader has no discard; where all have 0x80, the usual blend is
        // the source itself, and no blend is made.
        const bool textured = mu.mode[0] != 0u;
        const uint32_t mostAlpha = boundAlpha(m, textured, m_maxAlpha[n], texelAlpha);
        const bool ownAlpha = m.shuffle == ChannelShuffle::None; // not made of another channel
        const uint32_t leastAlpha = ownAlpha ? boundAlpha(m, textured, m_minAlpha[n], texelLeast) : 0u;
        const bool passesAll = !map && m.destinationAlphaTest < 0 &&
                               (m.alphaFail != AlphaFail::Nothing ||
                                alwaysPasses(m.alphaTest, m.alphaRef, leastAlpha, ownAlpha ? mostAlpha : 255u));
        const bool opaque = !map && m.blending && leastAlpha == 0x80u && mostAlpha == 0x80u &&
                            m.srcFactor == BlendFactor::SrcAlpha && m.dstFactor == BlendFactor::InvSrcAlpha &&
                            m.blendOp == BlendOp::Add;
        // A blend weighted past 1 (Over): its C, As or FIX, and how far.
        Over over = Over::None;
        bool split = false;
        if (m.blending && !map) // the map shader's alpha stays within 1
        {
            const bool bySource = m.srcFactor == BlendFactor::SrcAlpha || m.srcFactor == BlendFactor::InvSrcAlpha ||
                                  m.dstFactor == BlendFactor::SrcAlpha || m.dstFactor == BlendFactor::InvSrcAlpha;
            const bool byFixed = m.srcFactor == BlendFactor::Fixed || m.srcFactor == BlendFactor::InvFixed ||
                                 m.dstFactor == BlendFactor::Fixed || m.dstFactor == BlendFactor::InvFixed;
            if ((bySource && mostAlpha > 0x80u) ||
                (byFixed && m.blendFactor > 0x80u))
            {
                const bool weighted = m.srcFactor == BlendFactor::SrcAlpha || m.srcFactor == BlendFactor::Fixed;
                const bool inverse = m.dstFactor == BlendFactor::InvSrcAlpha || m.dstFactor == BlendFactor::InvFixed;
                if (weighted && (m.dstFactor == BlendFactor::One || m.dstFactor == BlendFactor::Zero))
                    over = Over::Weighted;
                // A model's triangles can lie over each other, which the two
                // steps cannot tell apart: its factor stays clamped.
                else if (weighted && inverse && m.blendOp == BlendOp::Add && !d.hasModel)
                    split = true;
                ++(over != Over::None || split ? m_meshCounts.overOne : m_meshCounts.overOneClamped);
                mu.wrap[3] = byFixed ? 1u + m.blendFactor : 0u;
            }
            else if (m.srcFactor == BlendFactor::SrcAlpha &&
                     (m.dstFactor == BlendFactor::One || m.dstFactor == BlendFactor::Zero))
                over = Over::Added;
        }
        const auto blendsBy = [](const Material &b, BlendFactor f, BlendFactor inverse) {
            return b.blending &&
                   (b.srcFactor == f || b.srcFactor == inverse || b.dstFactor == f || b.dstFactor == inverse);
        };
        // A factor of the target's alpha, stored whole, is A / 0xFF where the
        // GS's is A / 0x80: Cs * Ad goes in twice. Asked before this draw may
        // end a mask below: it blends by the alpha the target still has.
        const bool byTarget =
            storesWholeAlpha(target) && blendsBy(m, BlendFactor::DstAlpha, BlendFactor::InvDstAlpha);
        const bool twice = byTarget && m.srcFactor == BlendFactor::DstAlpha && m.blendOp == BlendOp::Add &&
                           (m.dstFactor == BlendFactor::Zero || m.dstFactor == BlendFactor::One);
        if (byTarget && !twice)
            ++m_meshCounts.alphaMixed;
        // Without dual-source blending, how the target stores the alpha this
        // draw leaves: whole where a mask is made (green into alpha), or
        // passed on over all of the target, by a draw that does not blend by
        // it. The next draw over all of the mask decides again.
        if (!m_dualSource && (m.colorWrite & 0x8u) != 0u)
        {
            const bool factor =
                split || (over == Over::None && blendsBy(m, BlendFactor::SrcAlpha, BlendFactor::InvSrcAlpha));
            const bool shuffled = m.shuffle == ChannelShuffle::GreenToAlpha;
            const bool passed = sourceWhole && m.textureAlpha && m.fixedTextureAlpha < 0;
            auto mask = m_wholeAlpha.find(target);
            if (!factor && (shuffled || (passed && covers(d, targetW, targetH))))
            {
                // Its size: a buffer also drawn as CT16 is declared twice as high.
                if (mask == m_wholeAlpha.end())
                    mask = m_wholeAlpha.emplace(target, std::array<float, 2>{}).first;
                for (const Vertex &v : d.vertices)
                    for (int i = 0; i < 2; ++i)
                        mask->second[i] = std::max(mask->second[i], std::min(v.position[i], i ? targetH : targetW));
            }
            else if (mask != m_wholeAlpha.end() && !passed && covers(d, mask->second[0], mask->second[1]))
            {
                m_wholeAlpha.erase(mask);
                mask = m_wholeAlpha.end();
            }
            if (mask != m_wholeAlpha.end() ? factor : passed)
                ++m_meshCounts.alphaMixed;
        }
        const bool whole = storesWholeAlpha(target);
        mu.test[0] = static_cast<uint32_t>(m.alphaTest);
        mu.test[1] = m.alphaRef;
        mu.test[2] = m.alphaFail == AlphaFail::Nothing ? 1u : 0u;
        mu.test[3] = m.fog ? 1u : 0u;
        mu.size[0] = m.textureWidth ? float(m.textureWidth) : ownW;
        mu.size[1] = m.textureHeight ? float(m.textureHeight) : ownH;
        mu.size[2] = ownW;
        mu.size[3] = ownH;
        mu.blend[0] = m.shuffle == ChannelShuffle::GreenToAlpha ? 1.0f : 0.0f;
        mu.blend[1] = linear ? 1.0f : 0.0f;
        mu.blend[2] = m.clampU ? 1.0f : 0.0f;
        mu.blend[3] = m.clampV ? 1.0f : 0.0f;
        mu.wrap[0] = m.wrapU;
        mu.wrap[1] = m.wrapV;
        if (m.sourceTarget == 0u)
        {
            mu.region[0] = m.regionU[0];
            mu.region[1] = m.regionU[1];
            mu.region[2] = m.regionV[0];
            mu.region[3] = m.regionV[1];
        }
        else if (m.sourceTarget == target)
        {
            // Its own pixels of the copy, which other targets may have grown.
            mu.region[2] = std::max(scale, 1u);
            mu.region[0] = uint32_t(targetW) * mu.region[2];
            mu.region[1] = uint32_t(targetH) * mu.region[2];
        }
        for (int i = 0; i < 3; ++i)
            mu.fogColor[i] = float(d.fogColor[i]) / 255.0f;
        // Texel UVs, unfiltered: read on the game's own pixel grid. A target
        // only near its own size: larger or smaller, each host pixel reads
        // its own place, which keeps the target's detail.
        const bool onGrid = !d.hasModel && (m.texture != 0u || m.sourceTarget != 0u) && !linear && larger == 1u &&
                            m.textureWidth == 1u && (m.sourceTarget == 0u || texelForPixel(d));
        if (onGrid)
            mu.fogColor[3] = float(std::max(scale, 1u));

        DrawUniforms du{};
        if (d.hasModel)
        {
            // The program's depthScale and depthMax (see clipAndDepth). The
            // cap is per vertex, before interpolation, as the program's.
            const double v22 = camera->viewport[10], v32 = camera->viewport[14];
            if (depthAttached)
                noteDepthRange(d.depthTarget, d.camera, float(v22), float(v32), m_meshCounts.frames);
            const bool scaled = d.depthScale != 1.0f && v22 != 0.0;
            const double s = scaled ? double(d.depthScale) : 1.0;
            clipAndDepth(d.model, camera->view, camera->projection, du.clip, du.depthRow, s,
                         scaled ? (1.0 - s) * (1.0 + v32 / v22) * 0.5 : 0.0);
            if (v22 != 0.0 && d.depthMax < 3.0e38f)
            {
                du.depthLimit[0] = float((1.0 - (double(d.depthMax) - v32) / v22) * 0.5);
                du.depthLimit[1] = 1.0f;
            }
            std::memcpy(du.viewport, camera->viewport, sizeof(du.viewport));
        }
        else
        {
            // Window space: x and y are the target's pixels, w is 1. The
            // game's window depth is linear in the projection's z / w
            // (Zgs = V22 * z / w + V32, V the camera's viewport), so the
            // clip z the vertex shader turns into reversed depth is
            // (Zgs - V32) / V22. With no camera yet, the V22 and V32 all the
            // game's cameras have: the clear before the first model must
            // leave the farthest depth behind it.
            for (int i = 0; i < 4; ++i)
                du.clip[i * 5] = du.viewport[i * 5] = 1.0f;
            const bool mapped = camera && camera->viewport[10] != 0.0f;
            const double v22 = mapped ? camera->viewport[10] : -8.34999e6, v32 = mapped ? camera->viewport[14] : 8.35e6;
            du.clip[10] = float(1.0 / v22);
            du.clip[14] = float(-v32 / v22);
            // (w - z) / 2 with w = 1 and z = (Zgs - V32) / V22, in double.
            du.depthRow[2] = float(-0.5 / v22);
            du.depthRow[3] = float(0.5 * (1.0 + v32 / v22));
            ++m_meshCounts.window;
        }
        du.target[0] = targetW;
        du.target[1] = targetH;
        du.target[2] = d.hasModel ? 0.0f : 1.0f; // fog per vertex
        // Half a host pixel, to where the GS samples (native_mesh.frag).
        du.target[3] = 0.5f / float(std::max(scale, 1u));
        std::memcpy(du.fog, d.fog, sizeof(du.fog));
        if (d.palette || d.sphere)
        {
            du.bones[0] = float(m_paletteAt[n]);
            du.bones[2] = (d.kept || d.cutFrom) && !m_keptWays.empty() ? 1.0f : 0.0f;
            std::memcpy(du.color, d.color, sizeof(du.color));
            std::memcpy(du.sphere, d.sphereRows, sizeof(du.sphere));
        }

        // Leaves cut out of their picture move a little in the wind (native_mesh.vert). Grown things
        // stand; what the game itself moves is no scenery.
        if (m_look.grass > 0 && d.scenery && d.hasModel && !d.palette && !d.sphere && m.alphaTest != Compare::Always)
            if (const auto leaf = m_images.find(m.texture); leaf != m_images.end() && leaf->second.kind == logic::kKindLeaves && leafPiece(d, leaf->second) == kLeafCards)
            {
                du.depthLimit[2] = 0.55f * lookTune(LookTune::LeafSway);
                du.depthLimit[3] = m_leafClock;
                du.bones[1] = std::max(std::hypot(d.model[0], d.model[1], d.model[2]), 1.0e-3f);
            }

        // The state this draw's calls are sent with (send).
        DrawCall call;
        call.vertexBuffer = vertexBufferOf(d);
        call.bones = d.palette != nullptr;
        call.sphere = d.sphere;
        if (m.blending && (m.srcFactor == BlendFactor::Fixed || m.srcFactor == BlendFactor::InvFixed ||
                           m.dstFactor == BlendFactor::Fixed || m.dstFactor == BlendFactor::InvFixed))
        {
            call.blendConstant = true;
            call.blendFactor = std::min(float(m.blendFactor) / 128.0f, 1.0f);
        }
        call.du = du;
        const uint32_t samplerKey = (linear ? 1u : 0u) | (m.clampU ? 2u : 0u) | (m.clampV ? 4u : 0u);
        SDL_GPUSampler *sampler = meshSampler(device, samplerKey);
        call.bindings[0] = {image, smoothly ? smoothly : sampler};
        call.bindings[1] = {palette, sampler};
        call.bindings[2] = {destination, sampler};

        const int32_t sx0 = std::clamp(d.scissor.x0, 0, int32_t(targetW));
        const int32_t sy0 = std::clamp(d.scissor.y0, 0, int32_t(targetH));
        const int32_t sx1 = std::clamp(d.scissor.x1, sx0, int32_t(targetW));
        const int32_t sy1 = std::clamp(d.scissor.y1, sy0, int32_t(targetH));
        const int32_t s = int32_t(std::max(scale, 1u));
        call.scissor = SDL_Rect{sx0 * s, sy0 * s, (sx1 - sx0) * s, (sy1 - sy0) * s};
        // `count` of the draw's indices from `from`, blended as `step` says.
        bool drawn = true;
        const auto draw = [&](uint32_t from, uint32_t count, Over step, int half = 0) {
            Material made = m;
            if (opaque)
                made.blending = false;
            if (half == 1)
                made.colorWrite &= 0x7u; // the second half reads the same alpha
            else if (half == 2)
                made.dstFactor = BlendFactor::One;
            if (step != Over::None && step != Over::Within)
                made.srcFactor = BlendFactor::One;
            if (step == Over::First)
            {
                made.dstFactor = BlendFactor::SrcAlpha; // C - 1
                made.blendOp = BlendOp::ReverseSubtract;
                made.colorWrite &= 0x7u;
                made.depthWrite = false; // the second step's test would meet it
            }
            else if (step == Over::Second)
            {
                made.dstFactor = BlendFactor::One;
                made.blendOp = BlendOp::Subtract;
            }
            // The alpha stored, apart from the blend's factor where both are needed.
            const bool factor = blendsBy(made, BlendFactor::SrcAlpha, BlendFactor::InvSrcAlpha);
            const bool dual = m_dualSource && factor && (made.colorWrite & 0x8u) != 0u;
            mu.alpha[1] = whole && (!factor || dual) ? 255.0f : 128.0f;
            // Where one alpha is both, the blend's factor keeps it.
            mu.alpha[2] = factor && !dual ? 0.0f : m.markAlpha ? 2.0f : m.alphaTopBit ? 1.0f : 0.0f;
            const bool solid = passesAll && (step == Over::None || step == Over::Weighted || step == Over::Added);
            const uint32_t reads = map ? kReadsMap : mu.mode[0] == 0u ? 1u : mu.mode[0] == 3u ? 2u : 0u;
            SDL_GPUGraphicsPipeline *pipeline =
                meshPipeline(device, pipelineKey(made, depthAttached, dual, solid, reads) |
                                         (d.palette ? 1u << 24 : 0u) | (d.sphere ? 2u << 24 : 0u));
            if (!pipeline)
            {
                drawn = false;
                return;
            }
            if (gpuTimes())
            {
                const std::string kind =
                    std::string("native ") + (target == m_sceneTarget ? "scene" : "t" + std::to_string(target)) +
                    (d.hasModel ? " 3d" : " 2d") +
                    (m.blending ? " blend" + std::to_string(int(m.srcFactor)) + "/" + std::to_string(int(m.dstFactor))
                                : std::string(" opaque")) +
                    (m.alphaTest != Compare::Always ? " test" : "") + (m.depthWrite ? " z" : "") +
                    (mu.mode[0] == 2u ? " index" : mu.mode[0] == 3u ? " target" : mu.mode[0] == 1u ? " rgba" : "");
                if (kind != timed)
                    timeLabel(commands, timed = kind);
            }
            mu.wrap[2] = static_cast<uint32_t>(step);
            call.mapBytes = 0u;
            if (map)
            {
                mapped.misc[0] = factor ? 255.0f / 128.0f : 1.0f; // the blend's scale
                static_assert(sizeof(mapped) <= sizeof(call.map) && std::is_trivially_copyable_v<MapUniforms>);
                std::memcpy(call.map.data(), &mapped, sizeof(mapped));
                call.mapBytes = uint32_t(sizeof(mapped));
            }
            // As drawn, for the surface pass (drawSurface): the same uniforms and bindings.
            if (m_recordSurface && n < m_surfaceRecords.size())
            {
                logic::SurfaceDraw kind;
                kind.hasModel = d.hasModel;
                kind.camera = camera != nullptr;
                kind.depthWrite = made.depthWrite;
                kind.depthAttached = depthAttached;
                kind.sameDepth = true; // asked again when replayed, by the scene's depth
                kind.map = map;
                // A target (a copy of its own, or another, which a later draw may grow and so
                // replace) or the destination alpha: only a draw that discards nothing.
                kind.readsCopy = m.sourceTarget != 0u || m.destinationAlphaTest >= 0;
                kind.solid = solid;
                kind.sameSize = true; // and by the scene's size
                SurfaceRecord &r = m_surfaceRecords[n];
                r.valid = logic::replays(kind);
                if (r.valid)
                {
                    r.solid = solid;
                    r.reads = reads;
                    r.targetW = targetW;
                    r.targetH = targetH;
                    r.scissor = call.scissor;
                    std::copy_n(call.bindings, 3, r.bindings);
                    r.plainSampler = smoothly ? sampler : nullptr;
                    std::copy_n(plainMode, 2, r.plainMode);
                    r.plainTaps = plainTaps;
                    // What a draw with no discard reads changes nothing written: the white texel,
                    // which lives as long as the renderer, in place of a target's texture.
                    if (kind.readsCopy)
                        for (SDL_GPUTextureSamplerBinding &b : r.bindings)
                            b.texture = m_white;
                    std::memcpy(r.draw.data(), &du, sizeof(du));
                    std::memcpy(r.material.data(), &mu, sizeof(mu));
                    // The eye, from the camera's world to view (row vectors).
                    const float *v = camera->view;
                    double eye[3];
                    for (int i = 0; i < 3; ++i)
                        eye[i] = -(double(v[12]) * v[i * 4] + double(v[13]) * v[i * 4 + 1] + double(v[14]) * v[i * 4 + 2]);
                    std::copy_n(d.model, 16, r.world);
                    for (int i = 0; i < 3; ++i)
                        r.world[12 + i] = float(double(d.model[12 + i]) - eye[i] * double(d.model[15]));
                }
            }
            if (count == 0u)
                return; // all of it faces away: only recorded
            call.pipeline = pipeline;
            call.mu = mu;
            call.firstIndex = m_drawn[n].first + from;
            call.count = count;
            queueCall(call);
        };
        // One drawn in parts by its own corners' alpha is left as it is, here and in every pass after.
        if (split && !twice)
            m_drawn[n] = {m_firstIndex[n], uint32_t(d.indices.size()), uint32_t(d.indices.size() + d.away.size())};
        const uint32_t total = m_drawn[n].count;
        if (twice)
        {
            draw(0u, total, over, 1);
            draw(0u, total, over, 2);
        }
        else if (!split)
            draw(0u, total, over);
        else
            for (const OverRun &run : overRuns(d, m.blendFactor > 0x80u && mu.wrap[3] != 0u, [&](uint32_t vertex) {
                     return boundAlpha(m, mu.mode[0] != 0u, vertex, texelAlpha) > 0x80u;
                 }))
            {
                draw(run.first, run.count, run.over ? Over::Within : Over::None);
                if (!run.over)
                    continue;
                draw(run.first, run.count, Over::First);
                draw(run.first, run.count, Over::Second);
            }
        ++(drawn ? m_meshCounts.drawn : m_meshCounts.noPipeline);
        m_meshCounts.solid += drawn && passesAll && !split;
        m_meshCounts.opaque += drawn && opaque;
    }
    if (holding)
        send(held);
}

SDL_GPUTexture *Renderer::copyTarget(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, SDL_GPUTexture *color,
                                     uint32_t width, uint32_t height, std::string &error)
{
    timeLabel(commands, "native copy");
    bool fresh = false;
    SDL_GPUTexture *copy = targetTexture(device, kFeedbackCopy, false, width, height, fresh, error);
    if (!copy)
        return nullptr;
    SDL_GPUCopyPass *pass = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureLocation from{}, to{};
    from.texture = color;
    to.texture = copy;
    SDL_CopyGPUTextureToTexture(pass, &from, &to, width, height, 1, false);
    SDL_EndGPUCopyPass(pass);
    ++m_meshCounts.copies;
    return copy;
}

// The buffer a draw's vertices are in: the frame's, or the kept pieces'.
SDL_GPUBuffer *Renderer::vertexBufferOf(const MeshDraw &d) const { return d.kept ? m_keptBuffer : m_vertexBuffer; }

void Renderer::bindVertices(SDL_GPURenderPass *pass, const MeshDraw &d, SDL_GPUBuffer *&bound) const
{
    if (vertexBufferOf(d) == bound)
        return;
    const SDL_GPUBufferBinding binding{bound = vertexBufferOf(d), 0u};
    SDL_BindGPUVertexBuffers(pass, 0, &binding, 1);
}

// How a pass that draws the scene's models again takes a vertex: `moved` by its bones (1), its uvs
// from its normal (2), as makeMeshPipeline has it.
struct AgainInput
{
    SDL_GPUVertexBufferDescription buffers[2]{};
    SDL_GPUVertexAttribute attributes[8]{};
    AgainInput(uint32_t moved, uint32_t own, SDL_GPUVertexInputState &state, bool ways = false)
    {
        buffers[0].pitch = sizeof(GpuVertex);
        buffers[0].input_rate = buffers[1].input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
        buffers[1].slot = 1u;
        buffers[1].pitch = sizeof(VertexBones);
        const SDL_GPUVertexAttribute all[4] = {{0u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(GpuVertex, position)},
                                               {1u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(GpuVertex, uv)},
                                               {2u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(GpuVertex, color)},
                                               {3u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT, offsetof(GpuVertex, fog)}};
        uint32_t used = 0u;
        while (used < own)
        {
            attributes[used] = all[used];
            ++used;
        }
        if (moved & 1u)
        {
            attributes[used++] = {4u, 1u, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4, offsetof(VertexBones, at)};
            attributes[used++] = {5u, 1u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, offsetof(VertexBones, weight)};
        }
        if (moved & 2u)
            attributes[used++] = {6u, 1u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, offsetof(VertexBones, normal)};
        if (ways) // round_logic.h packWay, where a draw with a model has no fog of its own
            attributes[used++] = {7u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM, offsetof(GpuVertex, fog)};
        state.vertex_buffer_descriptions = buffers;
        state.num_vertex_buffers = moved ? 2u : 1u;
        state.vertex_attributes = attributes;
        state.num_vertex_attributes = used;
    }
    AgainInput(const AgainInput &) = delete;
    AgainInput &operator=(const AgainInput &) = delete;
};

// The vertex shader of the surface pass and the mirror, by how the GPU moves a vertex.
static SDL_GPUShader *againVertex(SDL_GPUDevice *device, uint32_t moved)
{
    static const struct
    {
        const void *code;
        size_t size;
    } kVertex[4] = {{kNativeMeshSurfaceVertSpirv, sizeof(kNativeMeshSurfaceVertSpirv)},
                    {kNativeMeshSurfaceBONESVertSpirv, sizeof(kNativeMeshSurfaceBONESVertSpirv)},
                    {kNativeMeshSurfaceSPHEREVertSpirv, sizeof(kNativeMeshSurfaceSPHEREVertSpirv)},
                    {kNativeMeshSurfaceBONESSPHEREVertSpirv, sizeof(kNativeMeshSurfaceBONESSPHEREVertSpirv)}};
    SDL_GPUShaderCreateInfo shader{};
    shader.code = static_cast<const uint8_t *>(kVertex[moved].code);
    shader.code_size = kVertex[moved].size;
    shader.entrypoint = "main";
    shader.format = SDL_GPU_SHADERFORMAT_SPIRV;
    shader.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    shader.num_uniform_buffers = 1u;
    shader.num_storage_buffers = moved & 1u;
    return prepared::shader(device, &shader);
}

static uint32_t movedBy(const MeshDraw &d) { return (d.palette ? 1u : 0u) | (d.sphere ? 2u : 0u); }

// The bones and normals beside the kept vertices, and the frame's palettes, once a pass.
void Renderer::bindMoved(SDL_GPURenderPass *pass, const MeshDraw &d, bool &bound) const
{
    if (bound || movedBy(d) == 0u)
        return;
    const SDL_GPUBufferBinding binding{m_keptBones, 0u};
    SDL_BindGPUVertexBuffers(pass, 1, &binding, 1);
    if (m_paletteBuffer)
        SDL_BindGPUVertexStorageBuffers(pass, 0, &m_paletteBuffer, 1);
    bound = true;
}

// A pass that draws the models again cannot draw the ones the GPU moves: the processor moves
// them all from now on.
static void moveOnProcessor(const char *pass)
{
    if (g_movedReady.exchange(false, std::memory_order_acq_rel))
        std::fprintf(stderr, "[native-pipeline] vertices are moved on the CPU, for the %s: %s\n", pass, SDL_GetError());
}

// What casts a shadow: it writes its depth, and is not light laid over the rest. By the depth
// and not the target: people are drawn into a layer of their own first.
static bool casts(const MeshDraw &d, Id depthTarget, uint8_t maxAlpha)
{
    const Material &m = d.material;
    return d.hasModel && d.depthTarget == depthTarget && m.depthWrite && m.depthTest != Compare::Always &&
           !(m.blending && m.dstFactor != BlendFactor::InvSrcAlpha) && maxAlpha >= 64u &&
           d.indices.size() + d.away.size() != 0u;
}

// The lowest ceiling among the scene's models over a place: something level enough to be one.
// `holes`: whether a material's picture has holes cut in it. Salgin's grid over the plaza made a
// story scene there a room, without its sun (11072); what light falls through is no roof.
template <typename Holes>
static float ceilingOver(const std::vector<MeshDraw> &draws, size_t last, Id depthTarget,
                         const std::vector<uint8_t> &maxAlpha, const float at[3], const Holes &holes,
                         float leanX = 0.0f, float leanZ = 0.0f)
{
    static std::vector<std::array<float, 3>> placed;
    float lowest = 0.0f;
    size_t by = 0;
    for (size_t n = 0; n < last; ++n)
    {
        const MeshDraw &d = draws[n];
        if (!casts(d, depthTarget, maxAlpha[n]) || d.palette) // what is alive is no ceiling
            continue;
        placed.clear();
        bool left = false, right = false, before = false, behind = false, over = false;
        const Vertex *const own = d.own();
        for (size_t k = 0, count = d.ownCount(); k < count; ++k)
        {
            const Vertex &in = own[k];
            std::array<float, 3> q;
            for (int i = 0; i < 3; ++i)
                q[i] = in.position[0] * d.model[i] + in.position[1] * d.model[4 + i] + in.position[2] * d.model[8 + i] +
                       d.model[12 + i] - at[i];
            q[0] -= q[1] * leanX; // a slanted way up, made upright
            q[2] -= q[1] * leanZ;
            left |= q[0] <= 0.0f;
            right |= q[0] >= 0.0f;
            before |= q[2] <= 0.0f;
            behind |= q[2] >= 0.0f;
            over |= q[1] > 20.0f;
            placed.push_back(q);
        }
        if (!(left && right && before && behind && over) || holes(d.material))
            continue;
        const auto ask = [&](const auto &indices) {
            for (size_t t = 0; t + 3u <= indices.size(); t += 3u)
            {
                const auto &a = placed[indices[t] - d.ownFirst], &b = placed[indices[t + 1u] - d.ownFirst],
                           &c = placed[indices[t + 2u] - d.ownFirst];
                const float s0 = a[0] * b[2] - a[2] * b[0], s1 = b[0] * c[2] - b[2] * c[0], s2 = c[0] * a[2] - c[2] * a[0];
                const float all = s0 + s1 + s2;
                if (std::fabs(all) < 1.0f || !((s0 >= 0 && s1 >= 0 && s2 >= 0) || (s0 <= 0 && s1 <= 0 && s2 <= 0)))
                    continue;
                const float high = (s1 * a[1] + s2 * b[1] + s0 * c[1]) / all;
                if (high > 20.0f && (lowest == 0.0f || high < lowest))
                {
                    lowest = high;
                    by = n;
                }
            }
        };
        ask(d.indices);
        ask(d.away);
    }
    // RG_ROOF_LOG: now and then, what it was that hung there.
    static const bool tell = std::getenv("RG_ROOF_LOG") != nullptr;
    if (static uint32_t beat = 0; tell && lowest > 0.0f && beat++ % 100u == 0u)
    {
        const MeshDraw &d = draws[by];
        std::fprintf(stderr, "[over] %.0f up%s: draw %zu of %zu, %zu + %zu indices of %zu corners, object %llx, blend %d %d/%d, alpha test %d %u, corners' alpha %u, texture %u, reads target %u, target %u, model at %.0f %.0f %.0f\n",
                     lowest, leanX != 0.0f || leanZ != 0.0f ? " sunward" : "", by, last, d.indices.size(), d.away.size(), d.ownCount(),
                     static_cast<unsigned long long>(d.object), int(d.material.blending), int(d.material.srcFactor), int(d.material.dstFactor),
                     int(d.material.alphaTest), unsigned(d.material.alphaRef), unsigned(maxAlpha[by]), unsigned(d.material.texture),
                     unsigned(d.material.sourceTarget), unsigned(d.target), d.model[12], d.model[13], d.model[14]);
    }
    return lowest;
}

namespace
{
// RG_SUN_LOG=1: how long this takes on the processor, added up until the log takes it.
struct Spent
{
    explicit Spent(std::atomic<uint32_t> &to) : m_to(to)
    {
        if (on())
            m_from = std::chrono::steady_clock::now();
    }
    ~Spent()
    {
        if (on())
            m_to.fetch_add(uint32_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - m_from).count()),
                           std::memory_order_relaxed);
    }
    Spent(const Spent &) = delete;
    Spent &operator=(const Spent &) = delete;
    static bool on()
    {
        static const bool log = std::getenv("RG_SUN_LOG") != nullptr;
        return log;
    }
    std::atomic<uint32_t> &m_to;
    std::chrono::steady_clock::time_point m_from;
};
} // namespace

// The kept casters near the camera into a new store, the rest let go: they are kept again when
// they are seen again.
void Renderer::packStanding(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, const float eye[3])
{
    SDL_GPUBufferCreateInfo info{};
    info.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    info.size = kStandingVertices * uint32_t(sizeof(GpuVertex));
    SDL_GPUBuffer *vertices = SDL_CreateGPUBuffer(device, &info);
    info.usage = SDL_GPU_BUFFERUSAGE_INDEX;
    info.size = kStandingIndices * uint32_t(sizeof(uint32_t));
    SDL_GPUBuffer *indices = SDL_CreateGPUBuffer(device, &info);
    if (!vertices || !indices)
    {
        if (vertices)
            SDL_ReleaseGPUBuffer(device, vertices);
        if (indices)
            SDL_ReleaseGPUBuffer(device, indices);
        return;
    }
    // The nearest first, until half the store is full.
    std::vector<std::pair<float, uint64_t>> order;
    for (const auto &[key, s] : m_standing)
        if (s.kept)
            order.emplace_back(std::hypot(s.middle[0] - eye[0], s.middle[1] - eye[1], s.middle[2] - eye[2]) - s.radius, key);
    std::sort(order.begin(), order.end());
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);
    uint32_t vertexCount = 0u, indexCount = 0u;
    for (const auto &[distance, key] : order)
    {
        Standing &s = m_standing[key];
        if (distance > logic::kFarOff || vertexCount + s.vertices > kStandingVertices / 2u ||
            indexCount + s.indices > kStandingIndices / 2u)
        {
            m_recordKept.erase(key);
            m_standing.erase(key);
            continue;
        }
        constexpr uint32_t kVertex = sizeof(GpuVertex), kIndex = sizeof(uint32_t);
        SDL_GPUBufferLocation from{m_standingVertices, s.firstVertex * kVertex}, to{vertices, vertexCount * kVertex};
        SDL_CopyGPUBufferToBuffer(copy, &from, &to, s.vertices * kVertex, false);
        from = {m_standingIndices, s.firstIndex * kIndex};
        to = {indices, indexCount * kIndex};
        SDL_CopyGPUBufferToBuffer(copy, &from, &to, s.indices * kIndex, false);
        s.vertexOffset += int32_t(vertexCount) - int32_t(s.firstVertex);
        s.firstVertex = vertexCount;
        s.firstIndex = indexCount;
        vertexCount += s.vertices;
        indexCount += s.indices;
    }
    SDL_EndGPUCopyPass(copy);
    SDL_ReleaseGPUBuffer(device, m_standingVertices);
    SDL_ReleaseGPUBuffer(device, m_standingIndices);
    m_standingVertices = vertices;
    m_standingIndices = indices;
    m_standingVertexCount = vertexCount;
    m_standingIndexCount = indexCount;
}

// The solid ceilings the frame drew, once each, and how low one hangs over one of the nine
// places around the party's leader. Also under a roof, where there is no sun map: or walking on
// below it would find no ceiling, and the sun come out.
void Renderer::rememberCeilings(size_t last, Id depthTarget, const float eye[3])
{
    const Spent spent(g_ceilingMicros);
    const uint64_t now = m_meshCounts.frames;
    const uint32_t place = g_placeNow.load(std::memory_order_relaxed);
    const bool trip = tripMade(m_ceilingTrips);
    if (trip || logic::anotherPlace(m_ceilingPlace, place, std::hypot(eye[0] - m_ceilingEye[0], eye[1] - m_ceilingEye[1], eye[2] - m_ceilingEye[2])))
    {
        m_ceilings.clear();
        m_roofs.clear();
        m_roofsKnown = false;
        g_openSpots.store(0, std::memory_order_relaxed);
        g_placeForgotten.fetch_add(1u, std::memory_order_relaxed);
    }
    m_ceilingPlace = place;
    std::copy_n(eye, 3, m_ceilingEye);
    m_ceilings.makeRoom(eye);
    if (now % 256u == 0u)
        m_ceilings.sweep(now / 4u);
    static std::vector<std::array<float, 3>> placed;
    // Looked for on one frame of four: a ceiling stands still, and this is a look-up a draw.
    for (size_t n = 0; n < last && now % 4u == 0u; ++n)
    {
        const MeshDraw &d = m_frameMeshes[n];
        if (!casts(d, depthTarget, m_maxAlpha[n]) || d.palette || d.ownCount() < 4u)
            continue;
        const uint32_t whole = d.whole ? d.whole : uint32_t(d.vertices.size());
        const Vertex *const own = d.own();
        uint64_t key = 0xcbf29ce484222325ull ^ whole;
        const auto mix = [&](const float *data, size_t count) {
            for (size_t i = 0; i < count; ++i)
            {
                uint32_t word;
                std::memcpy(&word, data + i, 4);
                key = (key ^ word) * 0x100000001b3ull;
                key ^= key >> 29;
            }
        };
        for (size_t k = 0; k < 4u; ++k)
            mix(own[k].position, 3u);
        mix(d.model, 16u);
        // Asked once for each thing that stands here: what is known costs a look-up a frame.
        if (!m_ceilings.wants(key, now / 4u) || cutNow(d.material) != 0u)
            continue;
        placed.clear();
        for (uint32_t k = 0; k < whole; ++k)
        {
            const float *p = own[k].position;
            std::array<float, 3> q;
            for (int i = 0; i < 3; ++i)
                q[i] = p[0] * d.model[i] + p[1] * d.model[4 + i] + p[2] * d.model[8 + i] + d.model[12 + i];
            placed.push_back(q);
        }
        const auto take = [&](const std::vector<uint32_t> &indices, size_t from) {
            for (size_t t = from; t + 3u <= indices.size(); t += 3u)
                m_ceilings.add(placed[indices[t] - d.ownFirst].data(), placed[indices[t + 1u] - d.ownFirst].data(),
                               placed[indices[t + 2u] - d.ownFirst].data());
        };
        take(d.indices, d.whole ? d.cutIndices : 0u);
        take(d.away, 0u);
    }
    static int asked = 0;
    const float angle = 0.785398f * float(asked), r = asked == 8 ? 0.0f : 120.0f;
    const float at[3] = {g_roofAt[0].load(std::memory_order_relaxed) + r * std::cos(angle), g_roofAt[1].load(std::memory_order_relaxed),
                         g_roofAt[2].load(std::memory_order_relaxed) + r * std::sin(angle)};
    const float centre[3] = {g_roofAt[0].load(std::memory_order_relaxed), at[1], g_roofAt[2].load(std::memory_order_relaxed)};
    const float over = m_ceilings.over(at);
    g_roofOver[asked].store(over > 0.0f ? over : asked != 8 && m_ceilings.walled(centre, at) ? -1.0f : 0.0f, std::memory_order_relaxed);
    if (asked == 8)
        g_floorKnown.store(m_ceilings.floorUnder(centre), std::memory_order_relaxed);
    asked = (asked + 1) % 9;
}

// The map of what hangs over each spot about the leader, for the finishing: looked at a little a
// frame, given to the shader every eighth.
void Renderer::uploadRoofs(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands)
{
    if (!g_openSky.load(std::memory_order_relaxed) || !g_roofKnown.load(std::memory_order_relaxed) ||
        !g_roofMapped.load(std::memory_order_relaxed))
    {
        m_roofsKnown = false;
        g_openSpots.store(0, std::memory_order_relaxed);
        return;
    }
    const Spent spent(g_ceilingMicros);
    const float at[3] = {g_roofAt[0].load(std::memory_order_relaxed), g_roofAt[1].load(std::memory_order_relaxed),
                         g_roofAt[2].load(std::memory_order_relaxed)};
    m_roofs.look(m_ceilings, at, 160);
    if (m_roofsKnown && (m_meshCounts.frames % 8u != 0u || !m_roofs.changed(at[1])))
        return;
    constexpr uint32_t kSide = logic::RoofMap::kSide, kBytes = kSide * kSide * 4u;
    if (!m_roofTexture)
    {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R32_FLOAT;
        info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = info.height = kSide;
        info.layer_count_or_depth = info.num_levels = 1u;
        m_roofTexture = SDL_CreateGPUTexture(device, &info);
        SDL_GPUTransferBufferCreateInfo transfer{};
        transfer.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        transfer.size = kBytes;
        m_roofTransfer = SDL_CreateGPUTransferBuffer(device, &transfer);
    }
    void *to = m_roofTexture && m_roofTransfer ? SDL_MapGPUTransferBuffer(device, m_roofTransfer, true) : nullptr;
    if (!to)
        return;
    std::memcpy(to, m_roofs.shown(at[1]).data(), kBytes);
    SDL_UnmapGPUTransferBuffer(device, m_roofTransfer);
    SDL_GPUCopyPass *copy = SDL_BeginGPUCopyPass(commands);
    SDL_GPUTextureTransferInfo source{};
    source.transfer_buffer = m_roofTransfer;
    source.pixels_per_row = source.rows_per_layer = kSide;
    SDL_GPUTextureRegion region{};
    region.texture = m_roofTexture;
    region.w = region.h = kSide;
    region.d = 1u;
    SDL_UploadToGPUTexture(copy, &source, &region, true);
    SDL_EndGPUCopyPass(copy);
    m_roofsKnown = true;
    g_openSpots.store(m_roofs.open(), std::memory_order_relaxed);
}

void Renderer::keepStanding(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, size_t last, Id depthTarget,
                            const SunView &sun)
{
    const Spent spent(g_keepMicros);
    m_standingOf.assign(last, nullptr);
    const uint64_t now = m_meshCounts.frames;
    const Camera *camera = nullptr;
    for (size_t n = 0; n < last && !camera; ++n)
        if (casts(m_frameMeshes[n], depthTarget, m_maxAlpha[n]))
            if (const auto it = m_cameras.find(m_frameMeshes[n].camera); it != m_cameras.end())
                camera = &it->second;
    if (!camera)
        return;
    const float *v = camera->view, *p = camera->projection;
    // Another place: the scene was away, or the camera is suddenly 20 m off.
    float eye[3], moved = 0.0f;
    for (int i = 0; i < 3; ++i)
    {
        eye[i] = -(v[12] * v[i * 4] + v[13] * v[i * 4 + 1] + v[14] * v[i * 4 + 2]);
        moved += (eye[i] - m_sunEye[i]) * (eye[i] - m_sunEye[i]);
        m_sunEye[i] = eye[i];
    }
    // Kept for the whole place: forgotten only at another one (the camera 20 m off in a frame, or
    // 5 m off after frames with no sun, as after a load), not when the store fills (what is kept
    // stays; nothing more is added) nor after a menu (Dah 2026-12-19: shadows came and went).
    // With effects_place_memory not even at a camera cut within the place (place_logic.h).
    m_recordLetGo.clear();
    const bool memory = g_placeMemory.load(std::memory_order_relaxed);
    const uint32_t placeNow = g_placeNow.load(std::memory_order_relaxed);
    const bool trip = tripMade(m_sunTrips);
    const bool other = memory ? trip || logic::anotherPlace(m_sunPlace, placeNow, std::sqrt(moved))
                              : moved > 400.0f * 400.0f || (now > m_sunFrame + 5u && moved > 100.0f * 100.0f);
    m_sunPlace = placeNow;
    if (other)
    {
        if (record::on() && !m_standing.empty())
            m_recordLetGo += "{\"why\":\"place\",\"count\":" + std::to_string(m_standing.size()) + "},";
        static const bool told = std::getenv("RG_KEPT_LOG") != nullptr;
        if (told)
            std::fprintf(stderr, "[kept] frame %u: another place, %zu let go\n", uint32_t(now), m_standing.size());
        m_recordKept.clear();
        m_standing.clear();
        m_standingVertexCount = m_standingIndexCount = 0u;
        g_castersLetGo.store(0u, std::memory_order_relaxed);
    }
    m_sunFrame = now;
    if (!m_standingVertices)
    {
        SDL_GPUBufferCreateInfo info{};
        info.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
        info.size = kStandingVertices * uint32_t(sizeof(GpuVertex));
        m_standingVertices = SDL_CreateGPUBuffer(device, &info);
        info.usage = SDL_GPU_BUFFERUSAGE_INDEX;
        info.size = kStandingIndices * uint32_t(sizeof(uint32_t));
        m_standingIndices = SDL_CreateGPUBuffer(device, &info);
    }
    if (!m_standingVertices || !m_standingIndices)
        return;
    if (memory && (m_standingVertexCount > kStandingVertices / 10u * 9u || m_standingIndexCount > kStandingIndices / 10u * 9u))
        packStanding(device, commands, eye);
    SDL_GPUCopyPass *copy = nullptr;
    // The poses each shape is drawn in this frame (standing_logic.h).
    static std::unordered_map<uint64_t, std::vector<const float *>> shapes;
    shapes.clear();
    for (size_t n = 0; n < last; ++n)
    {
        const MeshDraw &d = m_frameMeshes[n];
        if (!casts(d, depthTarget, m_maxAlpha[n]) || d.palette || d.ownCount() < 4u)
            continue;
        uint64_t key = 0xcbf29ce484222325ull;
        const auto mix = [&](const void *data, size_t bytes) {
            for (size_t at = 0; at + 4u <= bytes; at += 4u)
            {
                uint32_t word;
                std::memcpy(&word, static_cast<const uint8_t *>(data) + at, 4);
                key = (key ^ word) * 0x100000001b3ull;
                key ^= key >> 29;
            }
        };
        // Its shape first (what it is, wherever it stands), then its place.
        // A torn cloth sways, a new shape every frame: known by its uv alone, so it is kept as it
        // hung when last taken, and its shadow stays when the camera looks away from it.
        const auto picture = m_images.find(d.material.texture);
        const bool sways = picture != m_images.end() && picture->second.highCloth;
        const Vertex *const own = d.own();
        for (size_t k = 0; k < 4u; ++k)
            logic::mixCorner(own[k].position, sways, mix); // and its uv
        const uint32_t whole = memory && d.whole ? d.whole : uint32_t(d.ownCount());
        const uint32_t cutAway = memory && d.whole ? d.cutIndices : 0u;
        const uint32_t texture = uint32_t(d.material.texture), count = whole;
        mix(&texture, 4u);
        mix(&count, 4u);
        const uint64_t shape = key;
        mix(d.model, sizeof(d.model));
        shapes[shape].push_back(d.model);
        Standing &s = m_standing[key];
        s.shape = shape;
        s.seenFor = s.lastSeen + 1u >= now ? s.seenFor + 1u : 1u;
        s.lastSeen = now;
        if (s.kept)
            m_standingOf[n] = &s;
        if (s.kept || s.seenFor < 4u)
            continue;
        const uint32_t vertices = whole, indices = uint32_t(d.indices.size() + d.away.size()) - cutAway;
        // Full: nothing more is kept, but the rest are still marked as seen (standing_logic.h
        // lets go of a kept caster that is not).
        if (m_standingVertexCount + vertices > kStandingVertices || m_standingIndexCount + indices > kStandingIndices)
            continue;
        if (!copy)
            copy = SDL_BeginGPUCopyPass(commands);
        constexpr uint32_t kVertex = sizeof(GpuVertex), kIndex = sizeof(uint32_t);
        SDL_GPUBufferLocation from{vertexBufferOf(d), m_firstVertex[n] * kVertex};
        SDL_GPUBufferLocation to{m_standingVertices, m_standingVertexCount * kVertex};
        SDL_CopyGPUBufferToBuffer(copy, &from, &to, vertices * kVertex, false);
        from = {m_indexBuffer, (m_firstIndex[n] + cutAway) * kIndex};
        to = {m_standingIndices, m_standingIndexCount * kIndex};
        SDL_CopyGPUBufferToBuffer(copy, &from, &to, indices * kIndex, false);
        s.material = d.material;
        s.object = d.object;
        std::memcpy(s.model, d.model, sizeof(s.model));
        float low[3] = {1e9f, 1e9f, 1e9f}, high[3] = {-1e9f, -1e9f, -1e9f};
        for (uint32_t k = 0; k < vertices; ++k)
            for (int i = 0; i < 3; ++i)
            {
                low[i] = std::min(low[i], own[k].position[i]);
                high[i] = std::max(high[i], own[k].position[i]);
            }
        for (int i = 0; i < 3; ++i)
        {
            s.middle[i] = d.model[12 + i];
            for (int j = 0; j < 3; ++j)
                s.middle[i] += 0.5f * (low[j] + high[j]) * d.model[j * 4 + i];
        }
        float size = 0.0f;
        for (int j = 0; j < 3; ++j)
        {
            const float *row = d.model + j * 4;
            size += 0.5f * (high[j] - low[j]) * std::sqrt(row[0] * row[0] + row[1] * row[1] + row[2] * row[2]);
        }
        s.radius = size;
        // Its indices name the frame's buffer it was copied from.
        s.vertexOffset = int32_t(m_standingVertexCount) - int32_t(m_firstVertex[n]);
        s.firstVertex = m_standingVertexCount;
        s.firstIndex = m_standingIndexCount;
        s.indices = indices;
        s.vertices = vertices;
        s.kept = true;
        // And how it looks, for the water's mirror.
        s.looks = false;
        if (n < m_surfaceRecords.size() && m_surfaceRecords[n].valid && d.material.sourceTarget == 0u && d.material.destinationAlphaTest < 0)
        {
            const SurfaceRecord &r = m_surfaceRecords[n];
            s.look = r.material;
            s.sampler = r.bindings[0].sampler;
            // Its smaller copies come and go; what is kept reads the game's own picture.
            if (r.plainSampler)
            {
                MaterialUniforms plain;
                std::memcpy(&plain, s.look.data(), sizeof(plain));
                plain.mode[0] = r.plainMode[0];
                plain.mode[3] = r.plainMode[1];
                plain.alpha[3] = float(r.plainTaps);
                std::memcpy(s.look.data(), &plain, sizeof(plain));
                s.sampler = r.plainSampler;
            }
            DrawUniforms as;
            std::memcpy(&as, r.draw.data(), sizeof(as));
            std::copy_n(as.fog, 4, s.fog);
            s.picture = d.material.texture;
            if (const auto larger = m_images.find(d.material.larger); larger != m_images.end() && larger->second.texture == r.bindings[0].texture)
                s.picture = d.material.larger;
            s.looks = true;
        }
        if (record::allowed())
        {
            // What it was kept with, for the recording to compare with what it is cut by later.
            RecordedKeep &keep = m_recordKept[key];
            keep.geometry = recordGeometry(d, &keep.blob);
            const auto tex = m_recordTextures.find(d.material.texture);
            keep.texture = tex != m_recordTextures.end() ? tex->second : RecordedTexels{};
            const Id pal = d.material.palette ? d.material.palette : keep.texture.palette;
            const auto paletteNow = m_recordPalettes.find(pal);
            keep.palette = paletteNow != m_recordPalettes.end() ? paletteNow->second : RecordedTexels{};
            keep.keptAt = now;
            keep.cut = cutNow(d.material);
        }
        m_standingVertexCount += vertices;
        m_standingIndexCount += indices;
    }
    if (copy)
        SDL_EndGPUCopyPass(copy);
    // Whether a ball of this place and size, and the shadow it throws for 40 m, meets the picture.
    const float way = std::sqrt(sun.along[0] * sun.along[0] + sun.along[1] * sun.along[1] + sun.along[2] * sun.along[2]);
    const auto project = [&](const float *q, float w, float *on) {
        float at[4];
        for (int j = 0; j < 4; ++j)
            at[j] = q[0] * v[j] + q[1] * v[4 + j] + q[2] * v[8 + j] + w * v[12 + j];
        for (int j = 0; j < 4; ++j)
            on[j] = at[0] * p[j] + at[1] * p[4 + j] + at[2] * p[8 + j] + at[3] * p[12 + j];
    };
    // 5 m further from the sun, on the picture: the same step for every caster.
    const float further[3] = {sun.along[0] / way * 100.0f, sun.along[1] / way * 100.0f, sun.along[2] / way * 100.0f};
    float stride[4];
    project(further, 0.0f, stride);
    const auto meets = [&](const float *middle, float radius) {
        radius += 50.0f;
        float first[4];
        project(middle, 1.0f, first);
        for (int step = 0; step <= 8; ++step)
        {
            float on[4];
            for (int j = 0; j < 4; ++j)
                on[j] = first[j] + stride[j] * float(step);
            if (on[3] > -radius && std::fabs(on[0]) < on[3] + radius * (std::fabs(p[0]) + 1.0f) &&
                std::fabs(on[1]) < on[3] + radius * (std::fabs(p[5]) + 1.0f))
                return true;
        }
        return false;
    };
    // Gone: what only passed by, and what the game has moved: an object drawn this frame
    // somewhere else than where it was kept (a door that opened). Not what is merely out of the
    // camera's sight or hidden behind a wall by the game's culling: that still casts (Dah
    // 2026-12-19: shadows of awnings vanished as the camera turned).
    // An object of many parts has a place for each: moved only if it stands at none of them.
    static std::unordered_map<uint64_t, std::vector<std::array<float, 3>>> placed;
    placed.clear();
    for (size_t n = 0; n < last; ++n)
        if (const MeshDraw &d = m_frameMeshes[n]; d.object != 0u && casts(d, depthTarget, m_maxAlpha[n]))
            placed[d.object].push_back({d.model[12], d.model[13], d.model[14]});
    // And what the camera plainly sees is not where it was kept: moved (a door that opened) or
    // gone (a crate that broke). Nothing tells the game's objects apart (MeshDraw::object is
    // never filled), so by its shape (standing_logic.h). RG_KEPT_STAY=1: as before, kept for
    // the whole place whatever happens.
    static const bool stay = [] {
        const char *value = std::getenv("RG_KEPT_STAY");
        return value && *value && *value != '0';
    }();
    uint32_t letGo = 0u;
    for (auto it = m_standing.begin(); it != m_standing.end();)
    {
        Standing &s = it->second;
        s.needed = s.kept && s.lastSeen != now && meets(s.middle, s.radius);
        bool gone = s.lastSeen != now && !s.kept;
        if (s.lastSeen != now && s.kept && s.object != 0u)
            if (const auto at = placed.find(s.object); at != placed.end())
                gone = std::none_of(at->second.begin(), at->second.end(), [&](const std::array<float, 3> &q) {
                    return std::fabs(q[0] - s.model[12]) + std::fabs(q[1] - s.model[13]) + std::fabs(q[2] - s.model[14]) <= 1.0f;
                });
        if (!gone && s.kept && !stay)
        {
            logic::KeptSight sight;
            sight.drawnNow = s.lastSeen == now;
            if (!sight.drawnNow)
            {
                sight.centreInView = logic::sphereInView(v, p, s.middle, 0.0f, false);
                sight.wholeInView = logic::sphereInView(v, p, s.middle, s.radius, true);
                sight.distance = std::sqrt((s.middle[0] - eye[0]) * (s.middle[0] - eye[0]) +
                                           (s.middle[1] - eye[1]) * (s.middle[1] - eye[1]) +
                                           (s.middle[2] - eye[2]) * (s.middle[2] - eye[2]));
                if (const auto at = shapes.find(s.shape); sight.centreInView && at != shapes.end())
                {
                    const float reach = std::max(2.0f * s.radius, 50.0f);
                    bool same = false, near = false;
                    for (const float *pose : at->second)
                    {
                        same = same || logic::samePose(pose, s.model);
                        near = near || std::fabs(pose[12] - s.model[12]) + std::fabs(pose[13] - s.model[13]) +
                                               std::fabs(pose[14] - s.model[14]) <= reach;
                    }
                    sight.movedNear = near && !same;
                }
            }
            logic::KeptCount count{s.movedFor, s.goneFor};
            gone = logic::letGo(count, sight);
            if (gone && record::on())
            {
                // Why, for the recording: moved (the same shape drawn close by in another pose),
                // or gone (its place plainly seen and nothing drawn there).
                m_recordLetGo += "{\"why\":\"";
                m_recordLetGo += count.moved >= logic::kMovedFrames ? "moved" : "gone";
                m_recordLetGo += "\",\"k\":";
                record::logic::hex(m_recordLetGo, it->first);
                m_recordLetGo += ",\"centreInView\":" + std::to_string(int(sight.centreInView)) +
                                 ",\"wholeInView\":" + std::to_string(int(sight.wholeInView)) + ",\"distance\":";
                record::logic::number(m_recordLetGo, sight.distance);
                m_recordLetGo += "},";
            }
            s.movedFor = count.moved;
            s.goneFor = count.gone;
            letGo += gone;
        }
        else if (gone && s.kept && record::on())
        {
            // A kept object that the game draws elsewhere this frame.
            m_recordLetGo += "{\"why\":\"object\",\"k\":";
            record::logic::hex(m_recordLetGo, it->first);
            m_recordLetGo += "},";
        }
        if (gone)
            m_recordKept.erase(it->first);
        it = gone ? m_standing.erase(it) : std::next(it);
    }
    // RG_KEPT_LOG=1: now and then, what throws a shadow and is not drawn: where, how large, for how
    // many frames unseen.
    static const bool keptLog = std::getenv("RG_KEPT_LOG") != nullptr;
    if (keptLog)
    {
        size_t seen = 0u;
        for (const auto &[key, s] : m_standing)
            seen += s.kept && s.lastSeen == now;
        std::fprintf(stderr, "[kept] frame %u: %zu of %zu drawn\n", uint32_t(now), seen, m_standing.size());
    }
    if (keptLog && now % 120u == 0u)
        for (const auto &[key, s] : m_standing)
            if (s.kept && s.lastSeen != now)
                std::fprintf(stderr, "[kept] %.0f %.0f %.0f, %.0f across, unseen since frame %u of %u, picture %llx, %u corners%s\n", s.middle[0], s.middle[1],
                             s.middle[2], 2.0f * s.radius, uint32_t(s.lastSeen), uint32_t(now), static_cast<unsigned long long>(s.material.texture), s.vertices, s.needed ? ", needed" : "");
    if (letGo)
        g_castersLetGo.fetch_add(letGo, std::memory_order_relaxed);
}

// The scene once more, its depths alone, from where the sun is: what stands in
// its way shades what lies behind (Rogue Galaxy: added). `last`: the draws of
// the scene end there.
// Where the scene's metal and glass lies: what the game laid a mirrored picture over, drawn once more at
// its own depth. By the depth and not the target, as the sun's: people are drawn into a layer first.
bool Renderer::drawShine(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, size_t last, Id depthTarget,
                         SDL_GPUTexture *depth, uint32_t width, uint32_t height, float targetW, float targetH, uint32_t scale)
{
    const auto shines = [&](const MeshDraw &d) {
        return d.shiny && d.hasModel && d.depthTarget == depthTarget && !d.indices.empty() && m_cameras.count(d.camera);
    };
    bool any = false;
    for (size_t n = 0; n < last && !any; ++n)
        any = shines(m_frameMeshes[n]);
    if (!any || m_shineFailed || !m_vertexBuffer || !m_indexBuffer)
        return false;
    if (m_shine && (m_shineW != width || m_shineH != height))
    {
        SDL_ReleaseGPUTexture(device, m_shine);
        m_shine = nullptr;
    }
    if (!m_shine)
    {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = m_shineW = width;
        info.height = m_shineH = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        m_shine = SDL_CreateGPUTexture(device, &info);
    }
    if (!m_shinePipelines[0])
    {
        SDL_GPUShaderCreateInfo shader{};
        shader.entrypoint = "main";
        shader.format = SDL_GPU_SHADERFORMAT_SPIRV;
        shader.code = reinterpret_cast<const uint8_t *>(kShineFragSpirv);
        shader.code_size = sizeof(kShineFragSpirv);
        shader.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        SDL_GPUShader *fragment = prepared::shader(device, &shader);
        SDL_GPUColorTargetDescription color{};
        color.format = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.fragment_shader = fragment;
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        info.depth_stencil_state.enable_depth_test = true;
        info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL; // reversed
        info.target_info.color_target_descriptions = &color;
        info.target_info.num_color_targets = 1u;
        info.target_info.has_depth_stencil_target = true;
        info.target_info.depth_stencil_format = m_depthFormat;
        for (uint32_t moved = 0u; moved < (m_moved ? 4u : 1u) && fragment; ++moved)
        {
            const AgainInput input(moved, 4u, info.vertex_input_state, true);
            info.vertex_shader = moved ? m_movedVertex[moved] : m_meshVertex;
            if (!info.vertex_shader || !(m_shinePipelines[moved] = prepared::pipeline(device, &info, "shine")))
            {
                if (moved)
                    moveOnProcessor("metal");
                break;
            }
        }
        if (fragment)
            SDL_ReleaseGPUShader(device, fragment);
    }
    if (!m_shine || !m_shinePipelines[0])
    {
        std::fprintf(stderr, "[native-pipeline] metal mirrors nothing: %s\n", SDL_GetError());
        m_shineFailed = true;
        return false;
    }
    timeLabel(commands, "native shine");
    SDL_GPUColorTargetInfo color{};
    color.texture = m_shine;
    color.load_op = SDL_GPU_LOADOP_CLEAR;
    color.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo against{};
    against.texture = depth;
    against.load_op = SDL_GPU_LOADOP_LOAD;
    against.store_op = SDL_GPU_STOREOP_STORE;
    against.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    against.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &color, 1u, &against);
    if (!pass)
        return false;
    SDL_GPUGraphicsPipeline *bound = nullptr;
    bool movedBound = false;
    const SDL_GPUBufferBinding indexBinding{m_indexBuffer, 0u};
    SDL_GPUBuffer *corners = nullptr; // the vertex buffer bound
    SDL_BindGPUIndexBuffer(pass, &indexBinding, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    const SDL_GPUViewport viewport{0.0f, 0.0f, targetW * float(scale), targetH * float(scale), 0.0f, 1.0f};
    SDL_SetGPUViewport(pass, &viewport);
    for (size_t n = 0; n < last; ++n)
    {
        const MeshDraw &d = m_frameMeshes[n];
        SDL_GPUGraphicsPipeline *const pipeline = m_shinePipelines[movedBy(d)];
        if (!shines(d) || !pipeline)
            continue;
        if (pipeline != bound)
            SDL_BindGPUGraphicsPipeline(pass, bound = pipeline);
        bindMoved(pass, d, movedBound);
        // As drawMeshes places it, to the bit.
        const Camera &camera = m_cameras[d.camera];
        DrawUniforms du{};
        const double v22 = camera.viewport[10], v32 = camera.viewport[14];
        const bool scaled = d.depthScale != 1.0f && v22 != 0.0;
        const double s = scaled ? double(d.depthScale) : 1.0;
        clipAndDepth(d.model, camera.view, camera.projection, du.clip, du.depthRow, s,
                     scaled ? (1.0 - s) * (1.0 + v32 / v22) * 0.5 : 0.0);
        if (v22 != 0.0 && d.depthMax < 3.0e38f)
        {
            du.depthLimit[0] = float((1.0 - (double(d.depthMax) - v32) / v22) * 0.5);
            du.depthLimit[1] = 1.0f;
        }
        std::memcpy(du.viewport, camera.viewport, sizeof(du.viewport));
        du.target[0] = targetW;
        du.target[1] = targetH;
        du.target[3] = 0.5f / float(std::max(scale, 1u));
        du.bones[0] = float(m_paletteAt[n]);
        SDL_PushGPUVertexUniformData(commands, 0, &du, sizeof(du));
        bindVertices(pass, d, corners);
        SDL_DrawGPUIndexedPrimitives(pass, m_drawn[n].count, 1, m_drawn[n].first, 0, 0);
    }
    SDL_EndGPURenderPass(pass);
    return true;
}

void Renderer::tellCarried(size_t last, Id depthTarget)
{
    const uint64_t now = m_meshCounts.frames;
    if (now % 512u == 0u)
        m_carriedShapes.sweep(now);
    m_carried.assign(last, 0u);
    for (size_t n = 0; n < last; ++n)
    {
        const MeshDraw &d = m_frameMeshes[n];
        if (!(d.scenery || d.shiny) || !d.hasModel || d.palette || d.depthTarget != depthTarget || d.ownCount() < 3u)
            continue;
        if (d.model[0] == 1.0f && d.model[5] == 1.0f && d.model[10] == 1.0f)
            continue;
        const Vertex *const own = d.own();
        uint64_t shape = 0xcbf29ce484222325ull ^ uint64_t(d.whole ? d.whole : d.ownCount()) ^ uint64_t(d.material.texture) << 32;
        for (size_t k = 0; k < 3u; ++k)
            for (int i = 0; i < 3; ++i)
            {
                uint32_t word;
                std::memcpy(&word, own[k].position + i, 4);
                shape = (shape ^ word) * 0x100000001b3ull;
                shape ^= shape >> 29;
            }
        m_carried[n] = m_carriedShapes.see(shape, d.model, now);
    }
}

// The surface pass (effects plan step 2): the scene's solid model draws once more, each with the
// uniforms and bindings drawMeshes drew it with (m_surfaceRecords) and the same vertex shader
// code, at an EQUAL depth test and no depth write: a pixel is written only where this draw
// made the depth the scene kept, so no bias and no halo. The fragment shader is the scene's
// own with DQ8_SURFACE: every discard it makes, this makes. What it writes: surface_logic.h.
// Which of the surface pass's setups: with Surface Detail, for solid draws alone, for one way of
// reading the texture (0: any), moved by the GPU (movedBy; those have the one shader that does for
// every draw, not six more of each kind to compile).
static uint32_t surfaceKey(bool detail, bool solid, uint32_t reads, uint32_t moved)
{
    return moved ? 6u + moved + (detail ? 16u : 0u) : (solid ? 3u : 0u) + std::min(reads, 2u) + (detail ? 16u : 0u);
}

SDL_GPUGraphicsPipeline *Renderer::makeSurfacePipeline(SDL_GPUDevice *device, uint32_t key, bool ahead)
{
    static const struct
    {
        const void *code;
        size_t size;
    } kFragments[2][2][3] = {
        {{{kNativeMeshSurfaceFragSpirv, sizeof(kNativeMeshSurfaceFragSpirv)},
          {kNativeMeshSurfaceReads0FragSpirv, sizeof(kNativeMeshSurfaceReads0FragSpirv)},
          {kNativeMeshSurfaceReads3FragSpirv, sizeof(kNativeMeshSurfaceReads3FragSpirv)}},
         {{kNativeMeshSurfaceSolidFragSpirv, sizeof(kNativeMeshSurfaceSolidFragSpirv)},
          {kNativeMeshSurfaceSolidReads0FragSpirv, sizeof(kNativeMeshSurfaceSolidReads0FragSpirv)},
          {kNativeMeshSurfaceSolidReads3FragSpirv, sizeof(kNativeMeshSurfaceSolidReads3FragSpirv)}}},
        {{{kNativeMeshSurfaceDetailFragSpirv, sizeof(kNativeMeshSurfaceDetailFragSpirv)},
          {kNativeMeshSurfaceDetailReads0FragSpirv, sizeof(kNativeMeshSurfaceDetailReads0FragSpirv)},
          {kNativeMeshSurfaceDetailReads3FragSpirv, sizeof(kNativeMeshSurfaceDetailReads3FragSpirv)}},
         {{kNativeMeshSurfaceDetailSolidFragSpirv, sizeof(kNativeMeshSurfaceDetailSolidFragSpirv)},
          {kNativeMeshSurfaceDetailSolidReads0FragSpirv, sizeof(kNativeMeshSurfaceDetailSolidReads0FragSpirv)},
          {kNativeMeshSurfaceDetailSolidReads3FragSpirv, sizeof(kNativeMeshSurfaceDetailSolidReads3FragSpirv)}}}};
    const bool detail = key >= 16u;
    const uint32_t kind = key & 15u, moved = kind > 6u ? kind - 6u : 0u;
    const bool solid = !moved && kind >= 3u;
    const uint32_t reads = moved ? 0u : kind % 3u;
    // Refused for good: not asked for again.
    const auto refuse = [&]() -> SDL_GPUGraphicsPipeline * {
        std::fprintf(stderr, "[native-pipeline] surface setup %x refused: %s\n", key, SDL_GetError());
        m_surfaceRefused.fetch_or(1u << key, std::memory_order_acq_rel);
        return nullptr;
    };
    if (!m_surfaceVertex[moved])
        return refuse();
    SDL_GPUShaderCreateInfo shader{};
    const auto &fragmentCode = kFragments[detail ? 1 : 0][solid ? 1 : 0][std::min(reads, 2u)];
    shader.code = static_cast<const uint8_t *>(fragmentCode.code);
    shader.code_size = fragmentCode.size;
    shader.entrypoint = "main";
    shader.format = SDL_GPU_SHADERFORMAT_SPIRV;
    shader.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    shader.num_samplers = 3u;
    shader.num_uniform_buffers = 2u;
    SDL_GPUShader *fragment = prepared::shader(device, &shader);
    if (!fragment)
        return refuse();
    SDL_GPUColorTargetDescription colors[2]{};
    colors[0].format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    // A layer blended over the ground covers as much of its detail as of its colour.
    colors[1].format = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
    SDL_GPUColorTargetBlendState &over = colors[1].blend_state;
    over.enable_blend = true;
    over.src_color_blendfactor = over.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    over.dst_color_blendfactor = over.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    over.color_blend_op = over.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = m_surfaceVertex[moved];
    info.fragment_shader = fragment;
    const AgainInput input(moved, 4u, info.vertex_input_state, true);
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE; // as the scene's: the producer culled
    info.rasterizer_state.enable_depth_clip = false;         // as the scene's: clamped
    info.depth_stencil_state.enable_depth_test = true;
    info.depth_stencil_state.enable_depth_write = false;
    info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_EQUAL;
    info.target_info.color_target_descriptions = colors;
    info.target_info.num_color_targets = detail ? 2u : 1u;
    info.target_info.has_depth_stencil_target = true;
    info.target_info.depth_stencil_format = m_depthFormat;
    SDL_GPUGraphicsPipeline *const pipeline = prepared::pipeline(device, &info, detail ? "surface detail" : "surface", key, ahead);
    SDL_ReleaseGPUShader(device, fragment);
    return pipeline ? pipeline : refuse();
}

// The surface pass's setups on a thread of their own, those wanted first.
void Renderer::prepareSurface(SDL_GPUDevice *device)
{
    if (m_surfacePipelines.running())
        return;
    for (uint32_t moved = 0u; moved < (m_moved ? 4u : 1u); ++moved)
        if (!m_surfaceVertex[moved])
            m_surfaceVertex[moved] = againVertex(device, moved);
    std::vector<uint32_t> keys;
    for (const bool detail : {true, false})
    {
        for (uint32_t moved = 0u; moved < (m_moved ? 4u : 1u); ++moved)
            keys.push_back(surfaceKey(detail, false, 0u, moved));
        for (const bool solid : {true, false})
            for (uint32_t reads = 0u; reads < 3u; ++reads)
                if (solid || reads != 0u)
                    keys.push_back(surfaceKey(detail, solid, reads, 0u));
    }
    m_surfacePipelines.start([this, device](const uint32_t &key, bool ahead) { return makeSurfacePipeline(device, key, ahead); }, keys, 1u);
}

bool Renderer::drawSurface(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, size_t last, Id depthTarget,
                           SDL_GPUTexture *depth, uint32_t width, uint32_t height, float targetW, float targetH,
                           uint32_t scale, const SunView *sun)
{
    g_surfaceDraws.store(-1, std::memory_order_relaxed);
    if (m_surfaceFailed || !m_vertexBuffer || !m_indexBuffer || !m_recordSurface)
        return false;
    last = std::min(last, std::min(m_frameMeshes.size(), m_surfaceRecords.size()));
    const auto replayed = [&](size_t n) {
        const SurfaceRecord &r = m_surfaceRecords[n];
        const MeshDraw &d = m_frameMeshes[n];
        return r.valid && d.depthTarget == depthTarget && !d.indices.empty() && r.targetW == targetW &&
               r.targetH == targetH;
    };
    bool any = false;
    for (size_t n = 0; n < last && !any; ++n)
        any = replayed(n);
    if (!any)
        return false;
    if (m_surface && (m_surfaceW != width || m_surfaceH != height))
    {
        SDL_ReleaseGPUTexture(device, m_surface);
        m_surface = nullptr;
        if (m_detail)
            SDL_ReleaseGPUTexture(device, m_detail);
        m_detail = nullptr;
    }
    if (!m_surface)
    {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = m_surfaceW = width;
        info.height = m_surfaceH = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        m_surface = SDL_CreateGPUTexture(device, &info);
    }
    // Surface Detail: a second picture, one number a pixel, only while it is on.
    if (m_detail && (m_detailFailed || m_look.detail <= logic::kDetailOff))
    {
        SDL_ReleaseGPUTexture(device, m_detail);
        m_detail = nullptr;
    }
    if (m_surface && !m_detail && !m_detailFailed && m_look.detail > logic::kDetailOff)
    {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = width;
        info.height = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        // (r: the factor; gb: the surface's smooth way.)
        m_detail = SDL_CreateGPUTexture(device, &info);
        if (!m_detail)
        {
            std::fprintf(stderr, "[native-pipeline] Surface Detail is off: %s\n", SDL_GetError());
            m_detailFailed = true;
        }
    }
    if (!m_surfaceVertex[0])
        m_surfaceVertex[0] = againVertex(device, 0u);
    // Made on a thread of their own from the start on (prepareSurface): half a second each stopped the
    // picture for two as a first save came up. Until they are there the picture goes without.
    const auto ready = [&](uint32_t key, SDL_GPUGraphicsPipeline *&out) {
        if (m_surfacePipelines.running())
            return m_surfacePipelines.poll(key, out);
        out = m_surfacePipelines.get(key, [&](const uint32_t &wanted, bool ahead) { return makeSurfacePipeline(device, wanted, ahead); });
        return true;
    };
    const auto refused = [&](uint32_t key) { return (m_surfaceRefused.load(std::memory_order_acquire) >> key & 1u) != 0u; };
    if (m_detail && refused(surfaceKey(true, false, 0u, 0u)))
        m_detailFailed = true; // its picture goes with the next frame
    const bool detail = m_detail && !m_detailFailed;
    if (!m_surface || !m_surfaceVertex[0] || refused(surfaceKey(detail, false, 0u, 0u)))
    {
        std::fprintf(stderr, "[native-pipeline] the surface pass is off, the depth's normals used\n");
        m_surfaceFailed = true;
        return false;
    }
    SDL_GPUGraphicsPipeline *whole[4] = {};
    bool all = ready(surfaceKey(detail, false, 0u, 0u), whole[0]);
    for (uint32_t moved = 1u; moved < 4u && movedReady(); ++moved)
    {
        if (!m_surfaceVertex[moved])
            m_surfaceVertex[moved] = againVertex(device, moved);
        const uint32_t key = surfaceKey(detail, false, 0u, moved);
        if (!m_surfaceVertex[moved] || refused(key))
            moveOnProcessor("surface pass");
        else
            all = ready(key, whole[moved]) && all;
    }
    if (!all || !whole[0])
        return false;
    // The ones for the solid and for how the texture is read are only quicker: till they are there,
    // the one that does for all.
    const auto pipelineFor = [&](bool solid, uint32_t reads) {
        const uint32_t key = surfaceKey(detail, solid, reads, 0u);
        SDL_GPUGraphicsPipeline *quicker = nullptr;
        return !refused(key) && ready(key, quicker) && quicker ? quicker : whole[0];
    };
    timeLabel(commands, "native surface");
    SDL_GPUColorTargetInfo colors[2]{};
    colors[0].texture = m_surface;
    colors[0].load_op = SDL_GPU_LOADOP_CLEAR; // 0: no surface, the depth's normal there
    colors[0].store_op = SDL_GPU_STOREOP_STORE;
    colors[1].texture = m_detail;
    colors[1].load_op = SDL_GPU_LOADOP_CLEAR;
    colors[1].store_op = SDL_GPU_STOREOP_STORE;
    colors[1].clear_color.r = logic::detailStored(1.0f); // nothing changed
    // What the bumps are lit by: the sun, or without one a light from high on one side.
    SurfaceDetailUniforms about{};
    if (detail)
    {
        float way[3] = {0.35f, 0.85f, 0.39f};
        if (sun)
            for (int i = 0; i < 3; ++i)
                way[i] = -sun->along[i];
        const float length = std::sqrt(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
        for (float &w : way)
            w /= std::max(length, 1.0e-9f);
        logic::easeWay(m_detailLight, way, m_detailLit, 0.05f);
        m_detailLit = true;
        std::copy_n(m_detailLight, 3, about.light);
        about.scale[0] = g_detailTune[2].load(std::memory_order_relaxed);
        about.scale[1] = g_detailTune[3].load(std::memory_order_relaxed);
        const bool deep = m_look.detail >= logic::kDetailDeep;
        about.scale[2] = deep ? g_detailTune[4].load(std::memory_order_relaxed) : 0.0f;
        about.scale[3] = deep ? g_detailTune[5].load(std::memory_order_relaxed) : 0.0f;
        about.light[3] = m_look.detail >= logic::kDetailShade ? 0.42f : 0.0f;
    }
    else
        m_detailLit = false;
    SDL_GPUDepthStencilTargetInfo against{};
    against.texture = depth;
    against.load_op = SDL_GPU_LOADOP_LOAD;
    against.store_op = SDL_GPU_STOREOP_STORE;
    against.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    against.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, colors, detail ? 2u : 1u, &against);
    if (!pass)
        return false;
    const SDL_GPUBufferBinding indexBinding{m_indexBuffer, 0u};
    SDL_GPUBuffer *corners = nullptr; // the vertex buffer bound
    SDL_BindGPUIndexBuffer(pass, &indexBinding, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    const SDL_GPUViewport viewport{0.0f, 0.0f, targetW * float(scale), targetH * float(scale), 0.0f, 1.0f};
    SDL_SetGPUViewport(pass, &viewport);
    SDL_GPUGraphicsPipeline *bound = nullptr;
    bool movedBound = false;
    int drawn = 0, detailed = 0;
    tellCarried(last, depthTarget);
    logic::FogColour fog;
    for (size_t n = 0; n < last; ++n)
    {
        if (!replayed(n))
            continue;
        const SurfaceRecord &r = m_surfaceRecords[n];
        {
            MaterialUniforms mu{};
            std::memcpy(&mu, r.material.data(), sizeof(mu));
            if (mu.test[3] != 0u)
                fog.see(mu.fogColor);
        }
        const MeshDraw &d = m_frameMeshes[n];
        SDL_GPUGraphicsPipeline *pipeline =
            movedBy(d) ? whole[movedBy(d)] : pipelineFor(r.solid, r.reads);
        if (!pipeline)
            continue; // its pixels keep the depth's normal
        bindMoved(pass, d, movedBound);
        if (pipeline != bound)
        {
            SDL_BindGPUGraphicsPipeline(pass, pipeline);
            bound = pipeline;
        }
        SurfaceDrawUniforms su{};
        std::memcpy(&su.draw, r.draw.data(), sizeof(DrawUniforms));
        std::copy_n(r.world, 16, su.world);
        SDL_PushGPUVertexUniformData(commands, 0, &su, sizeof(su));
        SDL_PushGPUFragmentUniformData(commands, 0, r.material.data(), sizeof(MaterialUniforms));
        uint32_t flags = logic::kSurfaceValid;
        if (d.shiny)
            flags |= logic::kSurfaceShiny;
        if (casts(d, depthTarget, m_maxAlpha[n]))
            flags |= logic::kSurfaceCaster;
        if (g_seeThrough.load(std::memory_order_relaxed) &&
            (m_laidFaint[n] || logic::faint(d.material.blending && d.material.srcFactor == BlendFactor::SrcAlpha, m_maxAlpha[n])))
            flags |= logic::kSurfaceFaint;
        const auto picture = m_images.find(d.material.texture);
        // A shine laid over someone's armour is theirs too.
        const bool person = m_carried[n] || (d.shiny ? d.palette != nullptr
                                                     : !d.scenery && (flags & logic::kSurfaceCaster) && !(flags & logic::kSurfaceFaint));
        const uint8_t kind = person                                     ? uint8_t(logic::kKindPerson)
                             : d.scenery && picture != m_images.end() ? picture->second.kind
                                                                        : uint8_t(logic::kKindNone);
        about.flags[0] = float(flags | logic::kindFlags(kind));
        if (detail)
        {
            // People and monsters keep the look they were drawn with.
            const bool scenery = d.scenery && !d.shiny && !person && r.reads != 1u;
            about.detail[0] = scenery ? g_detailTune[0].load(std::memory_order_relaxed) : 0.0f;
            // Leaves have none: light and dark painted on a card are no hollows, and seen aslant they blinked.
            about.detail[1] = scenery && kind != logic::kKindLeaves && kind != logic::kKindWater && m_look.detail >= logic::kDetailBumps ? g_detailTune[1].load(std::memory_order_relaxed) : 0.0f;
            about.detail[2] = !d.material.blending ? 0.0f
                              : d.material.srcFactor == BlendFactor::SrcAlpha && d.material.dstFactor == BlendFactor::InvSrcAlpha ? 1.0f
                                                                                                                                   : 2.0f;
            about.sand[3] = scenery && kind == logic::kKindSand && m_look.detail >= logic::kDetailBumps ? 0.13f : 0.0f;
            if (about.sand[3] > 0.0f)
                if (const auto from = m_cameras.find(d.camera); from != m_cameras.end())
                {
                    const float *v = from->second.view;
                    for (int i = 0; i < 3; ++i)
                        about.sand[i] = -(v[12] * v[i * 4] + v[13] * v[i * 4 + 1] + v[14] * v[i * 4 + 2]);
                }
            detailed += scenery;
        }
        // Without the detail the shader's block is the flags alone.
        SDL_PushGPUFragmentUniformData(commands, 1, &about, detail ? sizeof(about) : sizeof(about.flags));
        SDL_BindGPUFragmentSamplers(pass, 0, r.bindings, 3);
        SDL_SetGPUScissor(pass, &r.scissor);
        bindVertices(pass, d, corners);
        SDL_DrawGPUIndexedPrimitives(pass, m_drawn[n].count, 1, m_drawn[n].first, 0, 0);
        ++drawn;
    }
    grassInto(commands, pass, detail ? 2 : 1);
    SDL_EndGPURenderPass(pass);
    g_surfaceDraws.store(drawn, std::memory_order_relaxed);
    m_surfaceFogKnown = fog.usable();
    std::copy_n(fog.rgb, 3, m_surfaceFog);
    static const bool log = std::getenv("RG_SURFACE_LOG") != nullptr;
    if (static int told = 0; log && told++ % 120 == 0)
        std::fprintf(stderr, "[surface] %d draws again of %zu, %d with detail, at %ux%u\n", drawn, last, detailed, width, height);
    return drawn > 0;
}

bool Renderer::drawSun(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, size_t last, Id depthTarget,
                       const SunView &sun, std::string &error)
{
    if (!m_vertexBuffer || !m_indexBuffer)
        return false;
    if (!m_sunMap)
    {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = m_depthFormat;
        info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = SunView::kSize * 2u;
        info.height = SunView::kSize;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        m_sunMap = SDL_CreateGPUTexture(device, &info);
    }
    if (!m_sunPipeline)
    {
        SDL_GPUShaderCreateInfo shader{};
        shader.entrypoint = "main";
        shader.format = SDL_GPU_SHADERFORMAT_SPIRV;
        shader.num_uniform_buffers = 1u;
        shader.code = reinterpret_cast<const uint8_t *>(kSunShadowVertSpirv);
        shader.code_size = sizeof(kSunShadowVertSpirv);
        shader.stage = SDL_GPU_SHADERSTAGE_VERTEX;
        SDL_GPUShader *vertex = prepared::shader(device, &shader);
        shader.code = reinterpret_cast<const uint8_t *>(kSunShadowFragSpirv);
        shader.code_size = sizeof(kSunShadowFragSpirv);
        shader.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        shader.num_samplers = 2u;
        SDL_GPUShader *fragment = prepared::shader(device, &shader);
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.fragment_shader = fragment;
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        info.rasterizer_state.enable_depth_clip = true; // the sky's dome stands outside the boxes
        info.rasterizer_state.enable_depth_bias = true;
        info.rasterizer_state.depth_bias_slope_factor = 1.5f;
        info.depth_stencil_state.enable_depth_test = true;
        info.depth_stencil_state.enable_depth_write = true;
        info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS;
        info.target_info.has_depth_stencil_target = true;
        info.target_info.depth_stencil_format = m_depthFormat;
        if (vertex && fragment)
        {
            const AgainInput input(0u, 2u, info.vertex_input_state);
            info.vertex_shader = vertex;
            m_sunPipeline = prepared::pipeline(device, &info, "sun");
        }
        if (m_sunPipeline && m_moved)
        {
            const AgainInput input(1u, 2u, info.vertex_input_state);
            shader.code = reinterpret_cast<const uint8_t *>(kSunShadowBonesVertSpirv);
            shader.code_size = sizeof(kSunShadowBonesVertSpirv);
            shader.stage = SDL_GPU_SHADERSTAGE_VERTEX;
            shader.num_samplers = 0u;
            shader.num_storage_buffers = 1u;
            info.vertex_shader = prepared::shader(device, &shader);
            if (info.vertex_shader)
            {
                m_sunMoved = prepared::pipeline(device, &info, "sun");
                SDL_ReleaseGPUShader(device, info.vertex_shader);
            }
            if (!m_sunMoved)
                moveOnProcessor("sun");
        }
        if (vertex)
            SDL_ReleaseGPUShader(device, vertex);
        if (fragment)
            SDL_ReleaseGPUShader(device, fragment);
    }
    if (!m_sunMap || !m_sunPipeline)
    {
        std::fprintf(stderr, "[native-pipeline] no sun shadows: %s\n", SDL_GetError());
        m_sunFailed = true;
        return false;
    }
    SDL_GPUDepthStencilTargetInfo depth{};
    depth.texture = m_sunMap;
    depth.load_op = SDL_GPU_LOADOP_CLEAR;
    depth.store_op = SDL_GPU_STOREOP_STORE;
    depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    depth.clear_depth = 1.0f;
    timeLabel(commands, "native sun");
    keepStanding(device, commands, last, depthTarget, sun);
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, nullptr, 0, &depth);
    if (!pass)
    {
        error = std::string("SDL_BeginGPURenderPass(sun): ") + SDL_GetError();
        return false;
    }
    SDL_GPUGraphicsPipeline *sunBound = nullptr;
    bool movedBound = false;
    const SDL_GPUBufferBinding indexBinding{m_indexBuffer, 0u};
    struct
    {
        float clip[16];
        float bones[4]; // x: the first row of the draw's palette
    } place{};
    struct
    {
        float size[4]; // the uv's scale to texels, the texture's size
        uint32_t mode[4]; // 0 whole, 1 a texture, 2 one by a palette; its colors; 1: black is clear
    } cut{};
    const bool cloths = g_highCloths.load(std::memory_order_relaxed);
    SDL_GPUTexture *bound = nullptr, *boundPalette = nullptr;
    // RG_SUN_ALONE=1: the cameras the scene was drawn with, every few seconds.
    static const bool log = std::getenv("RG_SUN_ALONE") != nullptr;
    static uint32_t frames = 0;
    {
        uint32_t here = 0u, kept = 0u, needed = 0u;
        for (size_t n = 0; n < last; ++n)
            here += casts(m_frameMeshes[n], depthTarget, m_maxAlpha[n]);
        for (const auto &[key, s] : m_standing)
        {
            kept += s.kept;
            needed += s.needed;
        }
        g_castersDrawn.store(here, std::memory_order_relaxed);
        g_castersKept.store(kept, std::memory_order_relaxed);
        g_castersNeeded.store(needed, std::memory_order_relaxed);
    }
    if (log)
    {
        size_t here = 0, kept = 0, away = 0;
        for (size_t n = 0; n < last; ++n)
            here += casts(m_frameMeshes[n], depthTarget, m_maxAlpha[n]);
        for (const auto &[key, s] : m_standing)
        {
            kept += s.kept;
            away += s.needed;
        }
        std::fprintf(stderr, "[sunmap] drawn %zu, kept %zu, needed out of sight %zu, let go %u; %u vertices %u indices\n",
                     here, kept, away, g_castersLetGo.load(std::memory_order_relaxed), m_standingVertexCount,
                     m_standingIndexCount);
    }
    if (log && frames++ % 120u == 0u)
    {
        std::unordered_map<Id, std::array<size_t, 3>> seen;
        for (size_t n = 0; n < last; ++n)
            if (const MeshDraw &d = m_frameMeshes[n]; d.hasModel && d.depthTarget == depthTarget)
            {
                auto &s = seen.try_emplace(d.camera, std::array<size_t, 3>{0u, 0u, n}).first->second;
                ++s[0];
                s[1] += d.material.depthWrite;
            }
        for (const auto &[id, s] : seen)
        {
            const float *v = m_cameras[id].view, *w = m_frameMeshes[s[2]].model;
            std::fprintf(stderr, "[sun] camera %u: %zu draws, %zu solid; view %.2f %.2f %.2f / %.2f %.2f %.2f / %.2f %.2f %.2f at %.0f %.0f %.0f; first model at %.0f %.0f %.0f\n",
                         id, s[0], s[1], v[0], v[1], v[2], v[4], v[5], v[6], v[8], v[9], v[10], v[12], v[13], v[14], w[12], w[13], w[14]);
        }
    }
    for (uint32_t box = 0; box < 2u; ++box)
    {
        const SDL_GPUViewport viewport{float(box * SunView::kSize), 0.0f, float(SunView::kSize), float(SunView::kSize),
                                       0.0f, 1.0f};
        SDL_SetGPUViewport(pass, &viewport);
        const SDL_Rect scissor{int(box * SunView::kSize), 0, int(SunView::kSize), int(SunView::kSize)};
        SDL_SetGPUScissor(pass, &scissor);
        const float *b = sun.boxes[box];
        // The world to the box, row vectors; y up in SDL's clip space.
        float to[4][3];
        for (int i = 0; i < 3; ++i)
        {
            to[i][0] = sun.across[i] * b[2];
            to[i][1] = -sun.down[i] * b[2];
            to[i][2] = sun.along[i];
        }
        to[3][0] = -b[0] * b[2];
        to[3][1] = b[1] * b[2];
        to[3][2] = sun.along[3];
        const auto within = [&](const Standing &s) {
            float u = -b[0], w = -b[1];
            for (int i = 0; i < 3; ++i)
            {
                u += sun.across[i] * s.middle[i];
                w += sun.down[i] * s.middle[i];
            }
            return std::max(std::fabs(u), std::fabs(w)) < 1.0f / b[2] + s.radius;
        };
        const auto cast = [&](const Material &m, const float *model, uint32_t count, uint32_t firstIndex,
                              int32_t vertexOffset, SDL_GPUGraphicsPipeline *pipeline, bool holes) {
            if (!cloths)
                if (const auto it = m_images.find(m.texture); it != m_images.end() && it->second.highCloth)
                    return;
            cut.mode[0] = 0u;
            SDL_GPUTexture *image = m_white, *palette = m_white;
            if (holes && m.texture != 0u && m.sourceTarget == 0u && m.textureAlpha &&
                (m.fixedTextureAlpha < 0 || m.alphaZeroOnBlack))
                if (const auto it = m_images.find(m.texture); it != m_images.end() && it->second.texture)
                {
                    const Image &img = it->second;
                    it->second.lastDrawn = m_meshCounts.frames;
                    const bool index = img.format == PixelFormat::Index8;
                    const auto p = index ? m_palettes.find(m.palette ? m.palette : img.palette) : m_palettes.end();
                    const uint8_t least = p != m_palettes.end() ? p->second.minAlpha : img.minAlpha;
                    if ((!index || p != m_palettes.end()) && (least < 64u || m.alphaZeroOnBlack))
                    {
                        image = img.texture;
                        cut.mode[0] = index ? 2u : 1u;
                        cut.mode[2] = m.fixedTextureAlpha >= 0 ? 1u : 0u;
                        if (index)
                        {
                            palette = p->second.texture;
                            cut.mode[1] = p->second.width;
                        }
                        cut.size[0] = m.textureWidth ? float(m.textureWidth) : float(img.width);
                        cut.size[1] = m.textureHeight ? float(m.textureHeight) : float(img.height);
                        cut.size[2] = float(img.width);
                        cut.size[3] = float(img.height);
                    }
                }
            if (image != bound || palette != boundPalette)
            {
                const SDL_GPUTextureSamplerBinding bindings[2] = {{image, meshSampler(device, 0u)},
                                                                  {palette, meshSampler(device, 0u)}};
                SDL_BindGPUFragmentSamplers(pass, 0, bindings, 2);
                bound = image;
                boundPalette = palette;
            }
            for (int i = 0; i < 4; ++i)
            {
                const float *row = model + i * 4;
                for (int j = 0; j < 3; ++j)
                    place.clip[i * 4 + j] = row[0] * to[0][j] + row[1] * to[1][j] + row[2] * to[2][j] + row[3] * to[3][j];
                place.clip[i * 4 + 3] = i == 3 ? 1.0f : 0.0f;
            }
            if (pipeline != sunBound)
                SDL_BindGPUGraphicsPipeline(pass, sunBound = pipeline);
            SDL_PushGPUVertexUniformData(commands, 0, &place, sizeof(place));
            SDL_PushGPUFragmentUniformData(commands, 0, &cut, sizeof(cut));
            SDL_DrawGPUIndexedPrimitives(pass, count, 1, firstIndex, vertexOffset, 0);
        };
        SDL_GPUBuffer *corners = nullptr; // the vertex buffer bound
        SDL_BindGPUIndexBuffer(pass, &indexBinding, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        for (size_t n = 0; n < last; ++n)
            if (const MeshDraw &d = m_frameMeshes[n];
                casts(d, depthTarget, m_maxAlpha[n]) && !m_laidFaint[n] && (!m_standingOf[n] || within(*m_standingOf[n])))
            {
                if (d.palette && !m_sunMoved)
                    continue;
                bindVertices(pass, d, corners);
                bindMoved(pass, d, movedBound);
                place.bones[0] = float(m_paletteAt[n]);
                // A shine's picture lies by its normals, which are not made here: no holes by it.
                cast(d.material, d.model, m_drawn[n].all, m_drawn[n].first, 0,
                     d.palette ? m_sunMoved : m_sunPipeline, !d.sphere);
            }
        if (!m_standingVertices || !m_standingIndices)
            continue;
        const SDL_GPUBufferBinding keptVertices{m_standingVertices, 0u}, keptIndices{m_standingIndices, 0u};
        SDL_BindGPUVertexBuffers(pass, 0, &keptVertices, 1);
        SDL_BindGPUIndexBuffer(pass, &keptIndices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        for (const auto &[key, s] : m_standing)
            if (s.needed && within(s))
                cast(s.material, s.model, s.indices, s.firstIndex, s.vertexOffset, m_sunPipeline, true);
    }
    SDL_EndGPURenderPass(pass);
    // RG_SUN_LOG=1: what becomes of Salgin's torn cloths, seen in the frame and kept.
    static const bool clothLog = std::getenv("RG_SUN_LOG") != nullptr;
    static uint32_t clothFrames = 0u;
    if (clothLog && ++clothFrames % 120u == 0u)
    {
        const auto isCloth = [&](const Material &m) {
            const auto it = m_images.find(m.texture);
            return it != m_images.end() && it->second.highCloth;
        };
        size_t pictures = 0u, seen = 0u, casting = 0u, faint = 0u, kept = 0u, needed = 0u;
        for (const auto &[id, image] : m_images)
            pictures += image.highCloth;
        for (size_t n = 0; n < last; ++n)
            if (isCloth(m_frameMeshes[n].material))
            {
                ++seen;
                casting += casts(m_frameMeshes[n], depthTarget, m_maxAlpha[n]);
                faint += m_laidFaint[n];
            }
        for (const auto &[key, s] : m_standing)
            if (s.kept && isCloth(s.material))
            {
                ++kept;
                needed += s.needed;
            }
        if (pictures != 0u)
            std::fprintf(stderr, "[cloths] shadow %s: %zu pictures; drawn %zu, able to cast %zu, faint %zu; kept %zu, needed %zu\n",
                         cloths ? "on" : "off", pictures, seen, casting, faint, kept, needed);
    }
    return true;
}

// The mirror's setups, by moved * 2 + blended: one of `moved`'s kinds of vertex, solid or blended.
SDL_GPUGraphicsPipeline *Renderer::makeMirrorPipeline(SDL_GPUDevice *device, uint32_t key, bool ahead)
{
    const uint32_t moved = key >> 1, blended = key & 1u;
    SDL_GPUShaderCreateInfo shader{};
    shader.entrypoint = "main";
    shader.format = SDL_GPU_SHADERFORMAT_SPIRV;
    shader.code = reinterpret_cast<const uint8_t *>(kNativeMeshMirrorFragSpirv);
    shader.code_size = sizeof(kNativeMeshMirrorFragSpirv);
    shader.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    shader.num_samplers = 4u;
    shader.num_uniform_buffers = 2u;
    SDL_GPUShader *const fragment = prepared::shader(device, &shader);
    SDL_GPUShader *const vertex = fragment ? againVertex(device, moved) : nullptr;
    SDL_GPUGraphicsPipeline *pipeline = nullptr;
    if (vertex)
    {
        SDL_GPUColorTargetDescription color{};
        color.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        color.blend_state.enable_blend = blended != 0u;
        color.blend_state.src_color_blendfactor = color.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        color.blend_state.dst_color_blendfactor = color.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        color.blend_state.color_blend_op = color.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vertex;
        info.fragment_shader = fragment;
        const AgainInput input(moved, 4u, info.vertex_input_state, true);
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        info.depth_stencil_state.enable_depth_test = true;
        info.depth_stencil_state.enable_depth_write = true;
        info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_GREATER_OR_EQUAL; // reversed
        info.target_info.color_target_descriptions = &color;
        info.target_info.num_color_targets = 1u;
        info.target_info.has_depth_stencil_target = true;
        info.target_info.depth_stencil_format = m_depthFormat;
        pipeline = prepared::pipeline(device, &info, "mirror", key, ahead);
    }
    if (!pipeline)
    {
        std::fprintf(stderr, "[native-pipeline] mirror setup %x refused: %s\n", key, SDL_GetError());
        m_mirrorRefused.fetch_or(1u << key, std::memory_order_acq_rel);
    }
    if (vertex)
        SDL_ReleaseGPUShader(device, vertex);
    if (fragment)
        SDL_ReleaseGPUShader(device, fragment);
    return pipeline;
}

// On a thread of their own from the start on: made as the first water came up, they stopped the
// picture for 0.9 s on a first start (2026-12-26).
void Renderer::prepareMirror(SDL_GPUDevice *device)
{
    if (m_mirrorSetups.running())
        return;
    std::vector<uint32_t> keys;
    for (uint32_t key = 0u; key < (m_moved ? 8u : 2u); ++key)
        keys.push_back(key);
    m_mirrorSetups.start([this, device](const uint32_t &key, bool ahead) { return makeMirrorPipeline(device, key, ahead); }, keys, 1u);
}

// Whether every one is there, or refused.
bool Renderer::mirrorReady(SDL_GPUDevice *device)
{
    if (m_mirrorReady)
        return true;
    const auto refused = [&](uint32_t key) { return (m_mirrorRefused.load(std::memory_order_acquire) >> key & 1u) != 0u; };
    bool all = true;
    for (uint32_t key = 0u; key < (m_moved ? 8u : 2u); ++key)
    {
        SDL_GPUGraphicsPipeline *&pipeline = key < 2u ? m_mirrorPipelines[key] : m_mirrorMoved[key & 1u][key >> 1];
        if (pipeline || refused(key))
            continue;
        if (m_mirrorSetups.running())
            all = m_mirrorSetups.poll(key, pipeline) && all;
        else
            pipeline = m_mirrorSetups.get(key, [&](const uint32_t &wanted, bool ahead) { return makeMirrorPipeline(device, wanted, ahead); });
    }
    if (!all)
        return false;
    for (uint32_t key = 2u; key < 8u; ++key)
        if (refused(key))
            moveOnProcessor("water's mirror");
    return m_mirrorReady = true;
}

// The scene as the water throws it back (mirror_logic.h): what stands over a level of water, drawn
// once more upside down under it by the same camera, so a place of the water shows what lies at the
// same place of this picture. Not only what the frame drew: what is kept of the place
// (keepStanding) as well, whole, so a mirrored wall stays when the camera tilts down and the wall
// itself leaves the picture. Only while water shows, only the box it takes, at twice the game's size.
bool Renderer::drawMirror(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, size_t last, Id depthTarget,
                          const MirrorView &water, const SunView *sun, float targetW, float targetH, uint32_t scale)
{
    const Spent spent(g_mirrorMicros);
    last = std::min(last, std::min(m_frameMeshes.size(), m_surfaceRecords.size()));
    if (m_mirrorFailed || !m_recordSurface || !m_vertexBuffer || !m_indexBuffer || last == 0u)
        return false;
    const Camera *camera = nullptr;
    for (size_t n = 0; n < last && !camera; ++n)
        if (const MeshDraw &d = m_frameMeshes[n]; m_surfaceRecords[n].valid && d.depthTarget == depthTarget)
            if (const auto it = m_cameras.find(d.camera); it != m_cameras.end())
                camera = &it->second;
    if (!camera)
        return false;
    // With no sun's map drawn this frame, what is kept is kept here.
    if (m_sunFrame != m_meshCounts.frames)
    {
        SunView none;
        none.along[1] = -1.0f;
        keepStanding(device, commands, last, depthTarget, none);
    }
    const uint32_t by = std::min(std::max(scale, 1u), 2u);
    const uint32_t width = uint32_t(targetW) * by, height = uint32_t(targetH) * by;
    if (m_mirror && (m_mirrorW != width || m_mirrorH != height))
    {
        SDL_ReleaseGPUTexture(device, m_mirror);
        SDL_ReleaseGPUTexture(device, m_mirrorDepth);
        m_mirror = m_mirrorDepth = nullptr;
    }
    if (!m_mirror)
    {
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        info.width = m_mirrorW = width;
        info.height = m_mirrorH = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        m_mirror = SDL_CreateGPUTexture(device, &info);
        info.format = m_depthFormat;
        info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        m_mirrorDepth = SDL_CreateGPUTexture(device, &info);
    }
    if (!m_mirrorSun)
    {
        SDL_GPUSamplerCreateInfo info{};
        info.min_filter = info.mag_filter = SDL_GPU_FILTER_LINEAR;
        info.address_mode_u = info.address_mode_v = info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        info.enable_compare = true;
        info.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
        m_mirrorSun = SDL_CreateGPUSampler(device, &info);
    }
    if (!mirrorReady(device))
        return false; // still being prepared: until then the water mirrors as before
    if (!m_mirror || !m_mirrorDepth || !m_mirrorSun || !m_mirrorPipelines[0] || !m_mirrorPipelines[1] || !m_sunMap)
    {
        // (The sun's map is made by the first sun: until then the water mirrors as before.)
        if (m_mirror && m_mirrorDepth && m_mirrorSun && m_mirrorPipelines[0] && m_mirrorPipelines[1])
            return false;
        std::fprintf(stderr, "[native-pipeline] the water's mirror is off, the picture mirrored as before: %s\n", SDL_GetError());
        m_mirrorFailed = true;
        return false;
    }
    timeLabel(commands, "native mirror");
    SDL_GPUColorTargetInfo color{};
    color.texture = m_mirror;
    color.load_op = SDL_GPU_LOADOP_CLEAR; // alpha 0: nothing there
    color.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo depth{};
    depth.texture = m_mirrorDepth;
    depth.load_op = SDL_GPU_LOADOP_CLEAR;
    depth.store_op = SDL_GPU_STOREOP_DONT_CARE;
    depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    depth.clear_depth = 0.0f; // reversed: the farthest
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &color, 1u, &depth);
    if (!pass)
        return false;
    const SDL_GPUViewport viewport{0.0f, 0.0f, float(width), float(height), 0.0f, 1.0f};
    SDL_SetGPUViewport(pass, &viewport);
    // The water's box, and as far past it as the waves reach.
    constexpr float kPast = 32.0f;
    const int x0 = int(std::clamp(water.box[0] - kPast, 0.0f, targetW)) * int(by), y0 = int(std::clamp(water.box[1] - kPast, 0.0f, targetH)) * int(by);
    const int x1 = int(std::clamp(water.box[2] + kPast, 0.0f, targetW)) * int(by), y1 = int(std::clamp(water.box[3] + kPast, 0.0f, targetH)) * int(by);
    const SDL_Rect scissor{x0, y0, std::max(x1 - x0, 1), std::max(y1 - y0, 1)};
    SDL_SetGPUScissor(pass, &scissor);
    const float *v = camera->view, *p = camera->projection;
    double eye[3];
    for (int i = 0; i < 3; ++i)
        eye[i] = -(double(v[12]) * v[i * 4] + double(v[13]) * v[i * 4 + 1] + double(v[14]) * v[i * 4 + 2]);
    struct
    {
        float plane[4], axes[3][4], boxes[2][4];
    } mirror{};
    mirror.plane[0] = float(double(water.level) + 1.0 - eye[1]);
    // As dark as the game's own shade on its people, near enough for moving water.
    mirror.plane[2] = sun ? 1.0f - 0.38f * water.sunShare : 1.0f;
    if (sun)
    {
        const float *axes[3] = {sun->across, sun->down, sun->along};
        for (int k = 0; k < 3; ++k)
        {
            std::copy_n(axes[k], 3, mirror.axes[k]);
            mirror.axes[k][3] = float(axes[k][0] * eye[0] + axes[k][1] * eye[1] + axes[k][2] * eye[2]) + (k == 2 ? sun->along[3] : 0.0f);
        }
        std::copy_n(&sun->boxes[0][0], 8, &mirror.boxes[0][0]);
    }
    SDL_GPUGraphicsPipeline *bound = nullptr;
    bool movedBound = false;
    uint32_t drawn = 0u, kept = 0u, unknown = 0u, noPicture = 0u;
    const auto draw = [&](const MeshDraw *d, const uint8_t *look, const float *model, const float *fog, const Material &m,
                          const SDL_GPUTextureSamplerBinding *bindings, uint32_t count, uint32_t firstIndex, int32_t vertexOffset) {
        SurfaceDrawUniforms su{};
        float under[16];
        logic::mirrored(model, water.level, under);
        const double v22 = camera->viewport[10], v32 = camera->viewport[14];
        const bool scaled = d && d->depthScale != 1.0f && v22 != 0.0;
        const double s = scaled ? double(d->depthScale) : 1.0;
        clipAndDepth(under, v, p, su.draw.clip, su.draw.depthRow, s, scaled ? (1.0 - s) * (1.0 + v32 / v22) * 0.5 : 0.0);
        std::memcpy(su.draw.viewport, camera->viewport, sizeof(su.draw.viewport));
        su.draw.target[0] = targetW;
        su.draw.target[1] = targetH;
        su.draw.target[3] = 0.5f / float(by);
        std::copy_n(fog, 4, su.draw.fog);
        std::copy_n(model, 16, su.world);
        for (int i = 0; i < 3; ++i)
            su.world[12 + i] = float(double(model[12 + i]) - eye[i] * double(model[15]));
        MaterialUniforms mu{};
        std::memcpy(&mu, look, sizeof(mu));
        mu.wrap[2] = 0u; // whole, not a step of a blend past 1
        mu.alpha[3] = 0.0f;
        const bool blended = m.blending && m.srcFactor == BlendFactor::SrcAlpha && m.dstFactor == BlendFactor::InvSrcAlpha;
        mirror.plane[1] = blended ? 1.0f : 0.0f;
        const uint32_t moved = d ? movedBy(*d) : 0u;
        if (moved != 0u)
        {
            if (!m_mirrorMoved[blended ? 1 : 0][moved])
                return;
            bindMoved(pass, *d, movedBound);
            su.draw.bones[0] = float(m_paletteAt[size_t(d - m_frameMeshes.data())]);
            std::copy_n(d->color, 4, su.draw.color);
            std::memcpy(su.draw.sphere, d->sphereRows, sizeof(su.draw.sphere));
        }
        if (SDL_GPUGraphicsPipeline *pipeline = moved ? m_mirrorMoved[blended ? 1 : 0][moved] : m_mirrorPipelines[blended ? 1 : 0];
            pipeline != bound)
            SDL_BindGPUGraphicsPipeline(pass, bound = pipeline);
        SDL_PushGPUVertexUniformData(commands, 0, &su, sizeof(su));
        SDL_PushGPUFragmentUniformData(commands, 0, &mu, sizeof(mu));
        SDL_PushGPUFragmentUniformData(commands, 1, &mirror, sizeof(mirror));
        const SDL_GPUTextureSamplerBinding all[4] = {bindings[0], bindings[1], bindings[2], {m_sunMap, m_mirrorSun}};
        SDL_BindGPUFragmentSamplers(pass, 0, all, 4);
        SDL_DrawGPUIndexedPrimitives(pass, count, 1, firstIndex, vertexOffset, 0);
    };
    const SDL_GPUBufferBinding indexBinding{m_indexBuffer, 0u};
    SDL_GPUBuffer *corners = nullptr; // the vertex buffer bound
    SDL_BindGPUIndexBuffer(pass, &indexBinding, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    // The water's box (and the waves' reach), -1 to 1 across the picture: what is thrown back
    // elsewhere is not drawn, nor what lies under the water or is a speck in it.
    float part[4];
    for (int k = 0; k < 2; ++k)
    {
        const float by1 = camera->viewport[k * 5], mid = camera->viewport[12 + k];
        const float a = (water.box[k] - kPast - mid) / by1, b = (water.box[2 + k] + kPast - mid) / by1;
        part[k] = std::min(a, b);
        part[2 + k] = std::max(a, b);
    }
    const auto shows = [&](const Standing &s) {
        const float under[3] = {s.middle[0], 2.0f * water.level - s.middle[1], s.middle[2]};
        return s.middle[1] + s.radius >= water.level && logic::ballMeets(v, p, under, s.radius, 0.02f, part);
    };
    const bool known = m_sunFrame == m_meshCounts.frames && m_standingOf.size() >= last && m_standingVertices && m_standingIndices;
    for (size_t n = 0; n < last; ++n)
    {
        const SurfaceRecord &r = m_surfaceRecords[n];
        const MeshDraw &d = m_frameMeshes[n];
        const Material &m = d.material;
        if (!r.valid || d.depthTarget != depthTarget || m.sourceTarget != 0u || m.destinationAlphaTest >= 0 ||
            !casts(d, depthTarget, m_maxAlpha[n]))
            continue;
        // Cut by the camera's edge: the whole one that is kept, below.
        if (known && m_standingOf[n] && ((m_standingOf[n]->looks && d.cutIndices != 0u) || !shows(*m_standingOf[n])))
            continue;
        DrawUniforms as;
        std::memcpy(&as, r.draw.data(), sizeof(as));
        bindVertices(pass, d, corners);
        draw(&d, r.material.data(), d.model, as.fog, m, r.bindings, m_drawn[n].all, m_drawn[n].first,
             0);
        ++drawn;
    }
    if (known)
    {
        static std::unordered_map<const Standing *, bool> whole; // drawn above, uncut
        whole.clear();
        for (size_t n = 0; n < last; ++n)
            if (const Standing *s = m_standingOf[n]; s && m_frameMeshes[n].cutIndices == 0u)
                whole[s] = true;
        const SDL_GPUBufferBinding keptVertices{m_standingVertices, 0u}, keptIndices{m_standingIndices, 0u};
        SDL_BindGPUVertexBuffers(pass, 0, &keptVertices, 1);
        SDL_BindGPUIndexBuffer(pass, &keptIndices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
        for (const auto &[key, s] : m_standing)
        {
            if (!s.kept || !shows(s) || whole.count(&s))
                continue;
            if (!s.looks)
            {
                ++unknown;
                continue;
            }
            SDL_GPUTextureSamplerBinding bindings[3] = {{m_white, s.sampler}, {m_white, s.sampler}, {m_white, s.sampler}};
            if (s.picture != 0u)
            {
                const auto it = m_images.find(s.picture);
                if (it == m_images.end() || !it->second.texture)
                {
                    ++noPicture;
                    continue;
                }
                it->second.lastDrawn = m_meshCounts.frames;
                bindings[0].texture = bindings[1].texture = it->second.texture;
                if (it->second.format == PixelFormat::Index8)
                {
                    const auto colours = m_palettes.find(s.material.palette ? s.material.palette : it->second.palette);
                    if (colours == m_palettes.end())
                    {
                        ++noPicture;
                        continue;
                    }
                    bindings[1].texture = colours->second.texture;
                }
            }
            draw(nullptr, s.look.data(), s.model, s.fog, s.material, bindings, s.indices, s.firstIndex, s.vertexOffset);
            ++kept;
        }
    }
    SDL_EndGPURenderPass(pass);
    // RG_SUN_LOG: now and then, what the mirror could not draw: this frame's large draws that are
    // no casters or not replayed, and what is kept without its look or picture.
    if (static uint32_t beat = 0; Spent::on() && beat++ % 90u == 0u)
    {
        uint32_t solid = 0u, notReplayed = 0u;
        for (size_t n = 0; n < last; ++n)
            if (const MeshDraw &d = m_frameMeshes[n]; d.hasModel && d.depthTarget == depthTarget)
            {
                const bool caster = casts(d, depthTarget, m_maxAlpha[n]);
                solid += caster;
                notReplayed += caster && !m_surfaceRecords[n].valid;
                if (caster && !m_surfaceRecords[n].valid && beat % 450u == 1u)
                    std::fprintf(stderr, "[mirror] not replayed: %zu + %zu indices, blend %d %d/%d fix %u, test %d, target alpha %d, reads target %u, function %d, texture %u, target %u\n",
                                 d.indices.size(), d.away.size(), int(d.material.blending), int(d.material.srcFactor), int(d.material.dstFactor),
                                 unsigned(d.material.blendFactor), int(d.material.alphaTest), int(d.material.destinationAlphaTest),
                                 unsigned(d.material.sourceTarget), int(d.material.function), unsigned(d.material.texture), unsigned(d.target));
            }
        std::fprintf(stderr, "[mirror] level %.0f box %.0f %.0f %.0f %.0f: %u of the frame (%u casters, %u not replayed), %u kept; left out %u without a look, %u without a picture\n",
                     water.level, water.box[0], water.box[1], water.box[2], water.box[3], drawn, solid, notReplayed, kept, unknown, noPicture);
    }
    g_mirrorDrawn.store(drawn, std::memory_order_relaxed);
    g_mirrorKept.store(kept, std::memory_order_relaxed);
    return true;
}

// The scene recording (scene_record.h). It reads what this frame drew and writes it out; it
// draws nothing and changes nothing the frame uses.

// The cutout drawSun's cast() would draw a caster with now: 0 none (solid), 1 its texture's
// alpha, 2 by its palette. The same test as cast()'s, without its side effects.
uint32_t Renderer::cutNow(const Material &m) const
{
    if (m.texture == 0u || m.sourceTarget != 0u || !m.textureAlpha || !(m.fixedTextureAlpha < 0 || m.alphaZeroOnBlack))
        return 0u;
    const auto it = m_images.find(m.texture);
    if (it == m_images.end() || !it->second.texture)
        return 0u;
    const Image &img = it->second;
    const bool index = img.format == PixelFormat::Index8;
    const auto p = index ? m_palettes.find(m.palette ? m.palette : img.palette) : m_palettes.end();
    const uint8_t least = p != m_palettes.end() ? p->second.minAlpha : img.minAlpha;
    if ((!index || p != m_palettes.end()) && (least < 64u || m.alphaZeroOnBlack))
        return index ? 2u : 1u;
    return 0u;
}

// geometry.bin's record of a draw's geometry: "GEOM", its hash, the counts of vertices, indices
// and indices facing away, then each vertex's position and uv, the indices, those facing away.
// Written once a recording; the hash either way.
uint64_t Renderer::recordGeometry(const MeshDraw &d, std::shared_ptr<const std::vector<uint8_t>> *blob)
{
    const uint32_t counts[3] = {uint32_t(d.ownCount()), uint32_t(d.indices.size()), uint32_t(d.away.size())};
    auto out = std::make_shared<std::vector<uint8_t>>();
    out->reserve(24u + counts[0] * 20u + (counts[1] + counts[2]) * 4u);
    const auto put = [&](const void *data, size_t bytes) {
        const auto *p = static_cast<const uint8_t *>(data);
        out->insert(out->end(), p, p + bytes);
    };
    put("GEOM", 4);
    const uint64_t none = 0u;
    put(&none, 8);
    put(counts, sizeof(counts));
    const Vertex *const own = d.own();
    for (uint32_t k = 0; k < counts[0]; ++k)
    {
        put(own[k].position, 12);
        put(own[k].uv, 8);
    }
    for (const auto *list : {&d.indices, &d.away})
        for (const uint32_t index : *list)
        {
            const uint32_t from = index - d.ownFirst;
            put(&from, 4);
        }
    const uint64_t hash = record::logic::hashBytes(out->data() + 12, out->size() - 12u);
    std::memcpy(out->data() + 4, &hash, 8);
    if (record::first(hash))
        record::write(record::Stream::Geometry, out->data(), out->size());
    if (blob)
        *blob = std::move(out);
    return hash;
}

// textures.bin: "TEXT", id, upload count, format, width, height, palette, scale, byte count, the
// texels; or "PALT", id, upload count, entries, byte count, the colours. Once for each upload.
void Renderer::recordTexels(const RecordedTexels &t, Id id, bool palette)
{
    if (!t.bytes || id == 0u || !record::first(record::logic::hashBytes(&t.generation, 4, (uint64_t(palette) << 40) ^ id)))
        return;
    std::vector<uint8_t> head;
    const auto put = [&](const void *data, size_t bytes) {
        const auto *p = static_cast<const uint8_t *>(data);
        head.insert(head.end(), p, p + bytes);
    };
    const uint32_t bytes = uint32_t(t.bytes->size());
    put(palette ? "PALT" : "TEXT", 4);
    put(&id, 4);
    put(&t.generation, 4);
    if (palette)
    {
        put(&t.width, 2);
    }
    else
    {
        const uint8_t format = uint8_t(t.format);
        put(&format, 1);
        put(&t.width, 2);
        put(&t.height, 2);
        put(&t.palette, 4);
        put(&t.scale, 1);
    }
    put(&bytes, 4);
    record::write(record::Stream::Textures, head.data(), head.size());
    record::write(record::Stream::Textures, t.bytes->data(), bytes);
}

// frames.jsonl: one line for this frame. `last`: the scene's draws end there; `sun`: the sun's
// map as drawn, or none.
void Renderer::recordFrame(size_t last, Id depthTarget, const SunView *sun, const float view[16])
{
    using record::logic::hex;
    using record::logic::number;
    using record::logic::numbers;
    std::string out;
    out.reserve(1u << 16);
    out += "{\"f\":" + std::to_string(record::frame()) + ",\"frames\":" + std::to_string(m_meshCounts.frames) +
           ",\"depthTarget\":" + std::to_string(depthTarget) + ",\"view\":";
    numbers(out, view, 16);
    std::unordered_map<Id, bool> cameras;
    for (size_t n = 0; n < last; ++n)
        if (m_frameMeshes[n].hasModel && m_frameMeshes[n].camera != 0u)
            cameras[m_frameMeshes[n].camera] = true;
    out += ",\"cameras\":{";
    bool firstCamera = true;
    for (const auto &[id, used] : cameras)
        if (const auto it = m_cameras.find(id); it != m_cameras.end())
        {
            out += firstCamera ? "\"" : ",\"";
            firstCamera = false;
            out += std::to_string(id) + "\":{\"view\":";
            numbers(out, it->second.view, 16);
            out += ",\"projection\":";
            numbers(out, it->second.projection, 16);
            out += ",\"viewport\":";
            numbers(out, it->second.viewport, 16);
            out += '}';
        }
    out += "},\"sun\":";
    if (sun)
    {
        out += "{\"across\":";
        numbers(out, sun->across, 3);
        out += ",\"down\":";
        numbers(out, sun->down, 3);
        out += ",\"along\":";
        numbers(out, sun->along, 4);
        out += ",\"boxes\":";
        numbers(out, &sun->boxes[0][0], 8);
        out += ",\"size\":" + std::to_string(SunView::kSize) + '}';
    }
    else
    {
        out += "null";
    }
    const auto texels = [&](const Material &m, std::string &to) {
        const auto tex = m_recordTextures.find(m.texture);
        const Id pal = m.palette ? m.palette : tex != m_recordTextures.end() ? tex->second.palette : 0u;
        const auto palNow = m_recordPalettes.find(pal);
        to += ",\"tex\":" + std::to_string(m.texture) +
              ",\"texGen\":" + std::to_string(tex != m_recordTextures.end() ? tex->second.generation : 0u) +
              ",\"pal\":" + std::to_string(pal) +
              ",\"palGen\":" + std::to_string(palNow != m_recordPalettes.end() ? palNow->second.generation : 0u) +
              ",\"cut\":" + std::to_string(cutNow(m)) + ",\"texSize\":[" + std::to_string(m.textureWidth) + ',' +
              std::to_string(m.textureHeight) + ']';
    };
    // The kept caster each draw is, by its key: only when drawSun ran this frame, since keepStanding
    // made m_standingOf then (and its pointers are this frame's).
    std::unordered_map<const Standing *, uint64_t> keyOf;
    if (sun)
        for (const auto &[key, s] : m_standing)
            keyOf[&s] = key;
    out += ",\"draws\":[";
    bool firstDraw = true;
    for (size_t n = 0; n < last; ++n)
    {
        const MeshDraw &d = m_frameMeshes[n];
        if (!d.hasModel || d.camera == 0u)
            continue;
        const Material &m = d.material;
        const bool caster = casts(d, depthTarget, m_maxAlpha[n]);
        out += firstDraw ? "{" : ",{";
        firstDraw = false;
        out += "\"n\":" + std::to_string(n) + ",\"g\":";
        hex(out, recordGeometry(d));
        out += ",\"model\":";
        numbers(out, d.model, 16);
        out += ",\"camera\":" + std::to_string(d.camera) + ",\"target\":" + std::to_string(d.target) +
               ",\"depthTarget\":" + std::to_string(d.depthTarget) + ",\"object\":";
        hex(out, d.object);
        texels(m, out);
        out += ",\"casts\":" + std::to_string(int(caster)) + ",\"kept\":";
        const auto keptAs = sun && n < m_standingOf.size() && m_standingOf[n] ? keyOf.find(m_standingOf[n]) : keyOf.end();
        hex(out, keptAs != keyOf.end() ? keptAs->second : 0u);
        out += ",\"depthWrite\":" + std::to_string(int(m.depthWrite)) +
               ",\"depthTest\":" + std::to_string(int(m.depthTest)) +
               ",\"alphaTest\":" + std::to_string(int(m.alphaTest)) + ",\"alphaRef\":" + std::to_string(m.alphaRef) +
               ",\"alphaFail\":" + std::to_string(int(m.alphaFail)) +
               ",\"textureAlpha\":" + std::to_string(int(m.textureAlpha)) +
               ",\"fixedTextureAlpha\":" + std::to_string(m.fixedTextureAlpha) +
               ",\"alphaZeroOnBlack\":" + std::to_string(int(m.alphaZeroOnBlack)) +
               ",\"blending\":" + std::to_string(int(m.blending)) + ",\"blend\":[" +
               std::to_string(int(m.srcFactor)) + ',' + std::to_string(int(m.dstFactor)) + ',' +
               std::to_string(int(m.blendOp)) + ',' + std::to_string(m.blendFactor) + "]" +
               ",\"function\":" + std::to_string(int(m.function)) + ",\"cullBack\":" + std::to_string(int(m.cullBack)) +
               ",\"fog\":" + std::to_string(int(m.fog)) + ",\"fogParams\":";
        numbers(out, d.fog, 4);
        out += ",\"fogColor\":[" + std::to_string(d.fogColor[0]) + ',' + std::to_string(d.fogColor[1]) + ',' +
               std::to_string(d.fogColor[2]) + "],\"shiny\":" + std::to_string(int(d.shiny)) + ",\"scenery\":" + std::to_string(int(d.scenery)) +
               ",\"hasNormals\":" + std::to_string(int(d.hasNormals)) +
               ",\"maxAlpha\":" + std::to_string(m_maxAlpha[n]) + ",\"pass\":" + std::to_string(d.pass) +
               ",\"source\":" + std::to_string(d.source) + ",\"depthScale\":";
        number(out, d.depthScale);
        out += ",\"strip\":" + std::to_string(int(d.indices.empty())) + '}';
        if (caster)
        {
            const auto tex = m_recordTextures.find(m.texture);
            if (tex != m_recordTextures.end())
            {
                recordTexels(tex->second, m.texture, false);
                const Id pal = m.palette ? m.palette : tex->second.palette;
                if (const auto p = m_recordPalettes.find(pal); p != m_recordPalettes.end())
                    recordTexels(p->second, pal, true);
            }
        }
    }
    out += "],\"kept\":[";
    bool firstKept = true;
    for (const auto &[key, s] : m_standing)
    {
        if (!s.kept)
            continue;
        out += firstKept ? "{\"k\":" : ",{\"k\":";
        firstKept = false;
        hex(out, key);
        const auto keep = m_recordKept.find(key);
        if (keep != m_recordKept.end())
        {
            if (keep->second.blob && record::first(keep->second.geometry))
                record::write(record::Stream::Geometry, keep->second.blob->data(), keep->second.blob->size());
            out += ",\"g\":";
            hex(out, keep->second.geometry);
            const Id pal = s.material.palette ? s.material.palette : keep->second.texture.palette;
            recordTexels(keep->second.texture, s.material.texture, false);
            recordTexels(keep->second.palette, pal, true);
            out += ",\"keptAt\":" + std::to_string(keep->second.keptAt) +
                   ",\"texGenKept\":" + std::to_string(keep->second.texture.generation) +
                   ",\"palGenKept\":" + std::to_string(keep->second.palette.generation) +
                   ",\"cutKept\":" + std::to_string(keep->second.cut);
        }
        texels(s.material, out);
        out += ",\"model\":";
        numbers(out, s.model, 16);
        out += ",\"middle\":";
        numbers(out, s.middle, 3);
        out += ",\"radius\":";
        number(out, s.radius);
        out += ",\"needed\":" + std::to_string(int(s.needed)) + ",\"seenFor\":" + std::to_string(s.seenFor) +
               ",\"lastSeen\":" + std::to_string(s.lastSeen) + ",\"movedFor\":" + std::to_string(s.movedFor) +
               ",\"goneFor\":" + std::to_string(s.goneFor) + ",\"object\":";
        hex(out, s.object);
        out += ",\"shape\":";
        hex(out, s.shape);
        out += '}';
    }
    out += "],\"letGo\":[";
    if (sun && !m_recordLetGo.empty())
        out.append(m_recordLetGo, 0, m_recordLetGo.size() - 1u); // without its last comma
    out += "]}";
    record::line(record::Stream::Frames, out);
}

bool Renderer::drawFrame(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, uint32_t scale, std::string &error)
{
    scale = std::max(scale, 1u);
    // RG_RECORD: Home starts and stops a scene recording (scene_record.h); nothing otherwise.
    record::step();
    // The scene starts each frame cleared (the game's own clears are not
    // records yet); every other target keeps what it holds.
    {
        SDL_GPUColorTargetInfo clear{};
        clear.texture = m_scene;
        clear.load_op = SDL_GPU_LOADOP_CLEAR;
        clear.store_op = SDL_GPU_STOREOP_STORE;
        // An alpha of 0x80, as the target stores it.
        clear.clear_color = SDL_FColor{0.0f, 0.0f, 0.0f, m_dualSource ? 128.0f / 255.0f : 1.0f};
        SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &clear, 1, nullptr);
        if (!pass)
        {
            error = std::string("SDL_BeginGPURenderPass(native scene clear): ") + SDL_GetError();
            return false;
        }
        SDL_EndGPURenderPass(pass);
        m_wholeAlpha.erase(m_sceneTarget);
    }
    if (!uploadMeshes(device, commands, error))
        return false;
    m_leafClock = float(double(SDL_GetTicks() % 628319u) * 0.001); // whole waves, as the grass's
    // The surface pass keeps each draw's uniforms as drawMeshes draws it (drawSurface).
    m_recordSurface = m_look.surface && m_look.finishScene && !m_surfaceFailed;
    if (m_recordSurface)
    {
        m_surfaceRecords.resize(m_frameMeshes.size());
        for (SurfaceRecord &r : m_surfaceRecords)
            r.valid = false;
    }
    else
        g_surfaceDraws.store(-1, std::memory_order_relaxed);
    // Who is faded in or out in a picture of their own (surface_logic.h LaidOver).
    m_laidFaint.assign(m_frameMeshes.size(), 0u);
    if (m_look.finishScene && g_seeThrough.load(std::memory_order_relaxed))
    {
        logic::LaidOver laid;
        for (size_t n = m_frameMeshes.size(); n-- > 0;)
        {
            const Material &m = m_frameMeshes[n].material;
            const bool byAlpha = m.blending && m.srcFactor == BlendFactor::SrcAlpha;
            const uint32_t most = laid.before(m_frameMeshes[n].target, m.sourceTarget, byAlpha ? std::min<uint32_t>(m_maxAlpha[n], 128u) : 128u);
            m_laidFaint[n] = logic::faint(true, most);
        }
    }
    // RG_NATIVE_FRAME_DUMP=N: the N-th frame's draws, one line each.
    static const uint64_t dumpFrame = [] {
        const char *v = std::getenv("RG_NATIVE_FRAME_DUMP");
        return v ? std::strtoull(v, nullptr, 10) : 0ull;
    }();
    // Or the frame after build/run/dump-gpu appears (the producer's trigger).
    const bool triggered = std::remove("build/run/dump-gpu") == 0;
    if (triggered)
    {
        std::fprintf(stderr, "[frame-dump] frame %llu (%zu draws)\n", (unsigned long long)m_meshCounts.frames,
                     m_frameMeshes.size());
    }
    if ((dumpFrame != 0u && m_meshCounts.frames == dumpFrame) || triggered)
    {
        m_dumpTargets = true;
        for (size_t n = 0; n < m_frameMeshes.size(); ++n)
        {
            const MeshDraw &d = m_frameMeshes[n];
            float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
            // A model's box is of its corners in the window, in front of the
            // camera or behind it alike; its z the window depth there.
            float z0 = 1e9f, z1 = -1e9f;
            const auto seen = m_cameras.find(d.camera);
            float clip[16]{}, row[4]{};
            const float *vp = nullptr;
            if (d.hasModel && seen != m_cameras.end())
            {
                clipAndDepth(d.model, seen->second.view, seen->second.projection, clip, row, 1.0, 0.0);
                vp = seen->second.viewport;
            }
            for (const Vertex &v : d.vertexList())
            {
                float at[3] = {v.position[0], v.position[1], v.position[2]};
                if (vp)
                {
                    float c4[4];
                    for (int j = 0; j < 4; ++j)
                        c4[j] = at[0] * clip[j] + at[1] * clip[4 + j] + at[2] * clip[8 + j] + clip[12 + j];
                    for (int j = 0; j < 3; ++j)
                        at[j] = c4[j] / c4[3] * vp[j * 5] + vp[12 + j];
                }
                x0 = std::min(x0, at[0]);
                y0 = std::min(y0, at[1]);
                z0 = std::min(z0, at[2]);
                x1 = std::max(x1, at[0]);
                y1 = std::max(y1, at[1]);
                z1 = std::max(z1, at[2]);
            }
            const Material &m = d.material;
            const float *c = d.vertexList().empty() ? nullptr : d.vertexList()[0].color;
            std::fprintf(stderr,
                         "[frame-dump] %4zu target %u depth %u %s src %s%u fn %d tcc %d blend %d/%d/%d fix %u write %x%s "
                         "atest %d/%u ztest %d zw %d tris %zu box %.0f,%.0f-%.0f,%.0f rgba %.0f,%.0f,%.0f,%.0f z %.0f..%.0f fog %.0f cam %u%s\n",
                         n, d.target, d.depthTarget, d.hasModel ? "3d" : "2d", m.sourceTarget ? "target " : "tex ",
                         m.sourceTarget ? m.sourceTarget : m.texture, int(m.function), int(m.textureAlpha),
                         m.blending ? int(m.srcFactor) : -1, int(m.dstFactor), int(m.blendOp), m.blendFactor, m.colorWrite, m.alphaTopBit ? " fba" : "", int(m.alphaTest), m.alphaRef, int(m.depthTest),
                         int(m.depthWrite), d.indices.size() / 3, x0, y0, x1, y1, c ? c[0] : 0.f, c ? c[1] : 0.f,
                         c ? c[2] : 0.f, c ? c[3] : 0.f, z0, z1,
                         d.vertexList().empty() ? 0.f : d.vertexList()[0].fog, d.camera, m.known ? "" : " (unknown)");
        }
    }
    // Where the scene's solid things end: the player's shading belongs on them, and not on the
    // haze, glows and subtitles the game lays over them before its own end of the scene.
    size_t solidEnd = SIZE_MAX; // the first draw past them
    // The grass goes in before the first light laid over the scene once most solid things are there: a
    // transporter's beams would otherwise be cut out in the shape of the blades standing in them.
    size_t grassAt = SIZE_MAX;
    if (m_look.finishScene && m_look.grass > 0)
    {
        const auto solid = [&](const MeshDraw &d) { return d.target == m_sceneTarget && d.hasModel && d.material.depthWrite; };
        size_t all = 0u, before = 0u;
        for (const MeshDraw &d : m_frameMeshes)
            all += solid(d);
        for (size_t n = 0; n < m_frameMeshes.size() && grassAt == SIZE_MAX; ++n)
        {
            const MeshDraw &d = m_frameMeshes[n];
            const Material &m = d.material;
            before += solid(d);
            if (before * 2u > all && d.target == m_sceneTarget && d.hasModel && !m.depthWrite && m.blending && m.dstFactor == BlendFactor::One)
                grassAt = n;
        }
        static const bool log = std::getenv("RG_GRASS_LOG") != nullptr;
        if (static int told = 0; log && told++ % 121 == 0)
            std::fprintf(stderr, "[grass] drawn before draw %zd of %zu, %zu of %zu solid ones done\n", ptrdiff_t(grassAt), m_frameMeshes.size(), before, all);
    }
    {
        size_t mark = 0;
        while (mark < m_frameMeshes.size() && !sceneEnds(m_frameMeshes[mark]))
            ++mark;
        size_t n = mark < m_frameMeshes.size() ? mark : 0;
        while (n > 0 && !(m_frameMeshes[n - 1].hasModel && m_frameMeshes[n - 1].material.depthWrite &&
                          !m_frameMeshes[n - 1].indices.empty()))
            --n;
        // People are drawn into a layer, and that then into the scene.
        if (n > 0)
            if (const Id layer = m_frameMeshes[n - 1].target; layer != m_frameMeshes[mark].target)
            {
                size_t laid = n;
                for (size_t k = n; k < mark && m_frameMeshes[k].target != layer; ++k)
                    if (m_frameMeshes[k].target == m_frameMeshes[mark].target &&
                        m_frameMeshes[k].material.sourceTarget == layer)
                        laid = k + 1;
                n = laid > n ? laid : mark;
            }
        if (n > 0 && n < mark && m_frameMeshes[n - 1].target == m_frameMeshes[mark].target)
            solidEnd = n;
        static const bool log = std::getenv("RG_SUN_ALONE") || std::getenv("RG_SURFACE_LOG");
        // Glows (light added, no depth of their own) drawn before the last solid thing: those are shaded.
        size_t glows = 0, after = 0;
        for (size_t k = 0; log && k < mark && k < m_frameMeshes.size(); ++k)
            if (const Material &m = m_frameMeshes[k].material; m.blending && !m.depthWrite && m.dstFactor == BlendFactor::One)
                ++(k < (solidEnd == SIZE_MAX ? mark : solidEnd) ? glows : after);
        static size_t most = 0;
        static int told = 0;
        if (log && (told++ % 120 == 0 || glows > most + 2))
            std::fprintf(stderr, "[solid] %zu draws, the mark at %zu, solid until %zu, glows before %zu after %zu\n", m_frameMeshes.size(), mark,
                         solidEnd == SIZE_MAX ? mark : solidEnd, glows, after);
        most = glows > most + 2 ? glows : told % 120 == 1 ? 0 : most;
    }
    bool finished = false;
    std::vector<Id> depthsCleared;
    std::unordered_map<Id, Id> depthOf; // the last depth each target was drawn with
    const size_t count = m_frameMeshes.size();
    size_t i = 0;
    while (i < count)
    {
        const Id target = m_frameMeshes[i].target;
        size_t j = i;
        Id depthId = 0u;
        while (j < count && m_frameMeshes[j].target == target)
        {
            const Id d = m_frameMeshes[j].depthTarget;
            if (d != 0u && depthId == 0u)
                depthId = d;
            else if (d != 0u && d != depthId)
                ++m_meshCounts.depthMismatch;
            ++j;
        }
        const size_t first = i;
        i = j;
        const auto declared = m_targets.find(target);
        if (declared == m_targets.end() || declared->second.width == 0u || declared->second.height == 0u)
        {
            m_meshCounts.noTarget += j - first;
            continue;
        }
        if (declared->second.format == PixelFormat::Depth32)
        {
            m_meshCounts.depthAsColor += j - first;
            continue;
        }
        const uint32_t gameW = declared->second.width, gameH = declared->second.height;
        const bool scene = target == m_sceneTarget;
        if (!scene)
            m_meshCounts.offscreen += j - first;
        SDL_GPUTexture *color = m_scene;
        uint32_t colorW = m_sceneWidth, colorH = m_sceneHeight;
        bool fresh = false;
        if (!scene)
        {
            color = targetTexture(device, target, false, gameW * scale, gameH * scale, fresh, error);
            if (!color)
                return false;
            colorW = m_gpuTargets[target].width;
            colorH = m_gpuTargets[target].height;
        }
        SDL_GPUColorTargetInfo colorInfo{};
        colorInfo.texture = color;
        colorInfo.load_op = fresh ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
        colorInfo.store_op = SDL_GPU_STOREOP_STORE;
        colorInfo.clear_color = SDL_FColor{0.0f, 0.0f, 0.0f, 0.0f};
        SDL_GPUDepthStencilTargetInfo depthInfo{};
        if (depthId != 0u)
        {
            bool depthFresh = false;
            depthInfo.texture = targetTexture(device, depthId, true, colorW, colorH, depthFresh, error);
            if (!depthInfo.texture)
                return false;
            const bool firstUse = std::find(depthsCleared.begin(), depthsCleared.end(), depthId) == depthsCleared.end();
            if (firstUse)
                depthsCleared.push_back(depthId);
            depthInfo.load_op = firstUse || depthFresh ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
            depthInfo.store_op = SDL_GPU_STOREOP_STORE;
            depthInfo.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
            depthInfo.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
            depthInfo.clear_depth = 0.0f;
            depthOf[target] = depthId;
        }
        // The player's shading, smooth edges and sharpening over the scene
        // just drawn, before the game's 2D.
        size_t a = first;
        bool grown = false;
        const auto growNow = [&] {
            const auto with = depthOf.find(target);
            if (grown || finished || !m_look.finishScene || !m_depthSampled || with == depthOf.end() || colorInfo.load_op != SDL_GPU_LOADOP_LOAD)
                return;
            const auto depth = m_gpuTargets.find(with->second);
            if (depth == m_gpuTargets.end() || !depth->second.texture)
                return;
            grown = true;
            timeLabel(commands, "native grass");
            drawGrass(device, commands, std::min(j, solidEnd), with->second, color, depth->second.texture, float(gameW), float(gameH), scale);
            timeLabel(commands, "native scene");
        };
        const auto finishScene = [&] {
            if (finished)
                return true;
            growNow();
            finished = true;
            const auto with = depthOf.find(target);
            if (!m_look.finishScene || !m_depthSampled || with == depthOf.end())
                return true;
            const auto depth = m_gpuTargets.find(with->second);
            if (depth == m_gpuTargets.end() || !depth->second.texture || colorInfo.load_op != SDL_GPU_LOADOP_LOAD)
                return true;
            SceneEnd end;
            // Before the copy: the grass is one of the scene's solid things.
            dq8::gfx::g_firePeopleCount = 0;
            if (g_firesWanted.load(std::memory_order_relaxed))
                peopleByFires(a, with->second);
            timeLabel(commands, "native grass");
            drawLife(device, commands, a, with->second, color, depth->second.texture, float(gameW), float(gameH), scale);
            end.copy = copyTarget(device, commands, color, colorW, colorH, error);
            if (!end.copy)
                return false;
            // The scene's window depth, as drawMeshes maps it.
            double v22 = -8.34999e6, v32 = 8.35e6;
            for (size_t n = 0; n < count; ++n)
                if (const MeshDraw &d = m_frameMeshes[n]; d.hasModel && d.target == target)
                    if (const auto it = m_cameras.find(d.camera);
                        it != m_cameras.end() && it->second.viewport[10] != 0.0f)
                    {
                        v22 = it->second.viewport[10];
                        v32 = it->second.viewport[14];
                        std::memcpy(end.view, it->second.view, sizeof(end.view));
                        break;
                    }
            {
                static int place = 0;
                const float *v = end.view, angle = 0.785398f * float(place), r = place == 8 ? 0.0f : 120.0f;
                float eye[3];
                for (int i = 0; i < 3; ++i)
                    eye[i] = -(v[12] * v[i * 4] + v[13] * v[i * 4 + 1] + v[14] * v[i * 4 + 2]);
                if (g_roofSticks.load(std::memory_order_relaxed) && g_roofKnown.load(std::memory_order_relaxed))
                    rememberCeilings(a, with->second, eye);
                uploadRoofs(device, commands);
                if (m_roofsKnown)
                {
                    end.roofs = m_roofTexture;
                    std::copy_n(m_roofs.centre(), 2, end.roofCentre);
                }
                eye[0] += r * std::cos(angle);
                eye[2] += r * std::sin(angle);
                const auto holes = [&](const Material &m) { return g_roofSticks.load(std::memory_order_relaxed) && cutNow(m) != 0u; };
                g_drawnOver[place].store(ceilingOver(m_frameMeshes, a, with->second, m_maxAlpha, eye, holes), std::memory_order_relaxed);
                const float leanX = g_sunwardX.load(std::memory_order_relaxed), leanZ = g_sunwardZ.load(std::memory_order_relaxed);
                g_drawnSunward[place].store(leanX != 0.0f || leanZ != 0.0f
                                                ? ceilingOver(m_frameMeshes, a, with->second, m_maxAlpha, eye, holes, leanX, leanZ)
                                                : 0.0f,
                                            std::memory_order_relaxed);
                place = (place + 1) % 9;
            }
            if (m_look.sunView && !m_sunFailed && m_look.sunView(end.view, end.sunView) &&
                drawSun(device, commands, a, with->second, end.sunView, error))
                end.sun = m_sunMap;
            if (MirrorView water; m_look.mirrorView && m_look.mirrorView(end.view, water) &&
                                  drawMirror(device, commands, a, with->second, water, end.sun ? &end.sunView : nullptr,
                                             float(gameW), float(gameH), scale))
            {
                end.mirror = m_mirror;
                end.mirrorLevel = water.level;
            }
            if (m_look.shine && drawShine(device, commands, a, with->second, depth->second.texture, colorW, colorH,
                                          float(gameW), float(gameH), scale))
                end.shine = m_shine;
            if (m_look.surface && drawSurface(device, commands, a, with->second, depth->second.texture, colorW,
                                              colorH, float(gameW), float(gameH), scale, end.sun ? &end.sunView : nullptr))
            {
                end.surface = m_surface;
                end.detail = m_detailFailed ? nullptr : m_detail;
                end.fogKnown = m_surfaceFogKnown;
                std::copy_n(m_surfaceFog, 3, end.fogColour);
            }
            end.commands = commands;
            end.color = color;
            end.depth = depth->second.texture;
            end.width = colorW;
            end.height = colorH;
            end.scale = scale;
            end.area = {0, 0, int32_t(gameW), int32_t(gameH)};
            end.depthBase = float(v22 + v32);
            end.depthRange = float(-2.0 * v22);
            if (record::on())
                recordFrame(a, with->second, end.sun ? &end.sunView : nullptr, end.view);
            timeLabel(commands, "native finish");
            m_look.finishScene(end);
            return true;
        };
        // A draw that reads the target it draws into (its texels, or its
        // alpha for the destination alpha test) reads a copy taken just
        // before it: the pass ends there, and the next one loads.
        const auto readsTarget = [&](const MeshDraw &d) {
            return d.material.sourceTarget == target || d.material.destinationAlphaTest >= 0;
        };
        while (a < j)
        {
            if (sceneEnds(m_frameMeshes[a]))
            {
                if (!finishScene())
                    return false;
                ++a;
                continue;
            }
            if (a == grassAt)
                growNow();
            const bool reads = readsTarget(m_frameMeshes[a]);
            size_t b = a + 1;
            while (b < j && b != solidEnd && b != grassAt && !readsTarget(m_frameMeshes[b]) && !sceneEnds(m_frameMeshes[b]))
                ++b;
            SDL_GPUTexture *copy = nullptr;
            if (reads && !(copy = copyTarget(device, commands, color, colorW, colorH, error)))
                return false;
            SDL_GPURenderPass *pass =
                SDL_BeginGPURenderPass(commands, &colorInfo, 1, depthId ? &depthInfo : nullptr);
            if (!pass)
            {
                error = std::string("SDL_BeginGPURenderPass(native target): ") + SDL_GetError();
                return false;
            }
            ++m_meshCounts.passes;
            const SDL_GPUViewport viewport{0.0f, 0.0f, float(gameW * scale), float(gameH * scale), 0.0f, 1.0f};
            SDL_SetGPUViewport(pass, &viewport);
            const GpuTarget &copied = m_gpuTargets[kFeedbackCopy]; // its texture may be the larger
            drawMeshes(device, commands, pass, a, b, target, depthId != 0u, float(gameW), float(gameH), scale,
                       copy, copied.width, copied.height);
            SDL_EndGPURenderPass(pass);
            colorInfo.load_op = SDL_GPU_LOADOP_LOAD;
            depthInfo.load_op = SDL_GPU_LOADOP_LOAD;
            a = b;
            if (a == solidEnd && !finishScene())
                return false;
        }
    }
    timeLabel(commands, "other");
    return true;
}

void Renderer::releaseMeshes(SDL_GPUDevice *device)
{
    releaseGrass(device);
    releaseLife(device);
    m_meshPipelines.clear([device](SDL_GPUGraphicsPipeline *pipeline) { SDL_ReleaseGPUGraphicsPipeline(device, pipeline); });
    for (SDL_GPUSampler *&sampler : m_meshSamplers)
    {
        if (sampler)
            SDL_ReleaseGPUSampler(device, sampler);
        sampler = nullptr;
    }
    for (SDL_GPUGraphicsPipeline *&pipeline : m_shinePipelines)
    {
        if (pipeline)
            SDL_ReleaseGPUGraphicsPipeline(device, pipeline);
        pipeline = nullptr;
    }
    if (m_shine)
        SDL_ReleaseGPUTexture(device, m_shine);
    m_shine = nullptr;
    m_shineFailed = false;
    m_surfacePipelines.clear([device](SDL_GPUGraphicsPipeline *pipeline) { SDL_ReleaseGPUGraphicsPipeline(device, pipeline); });
    m_surfaceRefused.store(0u, std::memory_order_release);
    if (m_detail)
        SDL_ReleaseGPUTexture(device, m_detail);
    m_detail = nullptr;
    m_detailFailed = m_detailLit = false;
    for (SDL_GPUShader *&shader : m_surfaceVertex)
    {
        if (shader)
            SDL_ReleaseGPUShader(device, shader);
        shader = nullptr;
    }
    m_mirrorSetups.clear([device](SDL_GPUGraphicsPipeline *pipeline) { SDL_ReleaseGPUGraphicsPipeline(device, pipeline); });
    m_mirrorRefused.store(0u, std::memory_order_release);
    m_mirrorReady = false;
    for (auto &kind : m_mirrorMoved)
        for (SDL_GPUGraphicsPipeline *&pipeline : kind)
            pipeline = nullptr;
    if (m_surface)
        SDL_ReleaseGPUTexture(device, m_surface);
    m_surface = nullptr;
    m_surfaceFailed = false;
    m_surfaceRecords.clear();
    m_recordSurface = false;
    if (m_sunPipeline)
        SDL_ReleaseGPUGraphicsPipeline(device, m_sunPipeline);
    if (m_sunMoved)
        SDL_ReleaseGPUGraphicsPipeline(device, m_sunMoved);
    m_sunMoved = nullptr;
    if (m_sunMap)
        SDL_ReleaseGPUTexture(device, m_sunMap);
    if (m_roofTexture)
        SDL_ReleaseGPUTexture(device, m_roofTexture);
    if (m_roofTransfer)
        SDL_ReleaseGPUTransferBuffer(device, m_roofTransfer);
    m_roofTexture = nullptr;
    m_roofTransfer = nullptr;
    m_roofsKnown = false;
    if (m_standingVertices)
        SDL_ReleaseGPUBuffer(device, m_standingVertices);
    if (m_standingIndices)
        SDL_ReleaseGPUBuffer(device, m_standingIndices);
    m_standingVertices = m_standingIndices = nullptr;
    m_standing.clear();
    m_standingVertexCount = m_standingIndexCount = 0u;
    m_sunPipeline = nullptr;
    m_sunMap = nullptr;
    m_sunFailed = false;
    for (SDL_GPUGraphicsPipeline *&pipeline : m_mirrorPipelines)
        pipeline = nullptr;
    for (SDL_GPUTexture **texture : {&m_mirror, &m_mirrorDepth})
    {
        if (*texture)
            SDL_ReleaseGPUTexture(device, *texture);
        *texture = nullptr;
    }
    if (m_mirrorSun)
        SDL_ReleaseGPUSampler(device, m_mirrorSun);
    m_mirrorSun = nullptr;
    m_mirrorFailed = false;
    if (m_meshVertex)
        SDL_ReleaseGPUShader(device, m_meshVertex);
    for (auto &dual : m_meshFragments)
        for (auto &solid : dual)
            for (SDL_GPUShader *&shader : solid)
            {
                if (shader)
                    SDL_ReleaseGPUShader(device, shader);
                shader = nullptr;
            }
    for (SDL_GPUShader **shader : {&m_mapVertex, &m_mapFragments[0], &m_mapFragments[1]})
    {
        if (*shader)
            SDL_ReleaseGPUShader(device, *shader);
        *shader = nullptr;
    }
    for (auto &[id, target] : m_gpuTargets)
        if (target.texture)
            SDL_ReleaseGPUTexture(device, target.texture);
    m_gpuTargets.clear();
    m_wholeAlpha.clear();
    if (m_white)
        SDL_ReleaseGPUTexture(device, m_white);
    if (m_vertexBuffer)
        SDL_ReleaseGPUBuffer(device, m_vertexBuffer);
    if (m_indexBuffer)
        SDL_ReleaseGPUBuffer(device, m_indexBuffer);
    if (m_keptBuffer)
        SDL_ReleaseGPUBuffer(device, m_keptBuffer);
    for (SDL_GPUBuffer **buffer : {&m_keptBones, &m_paletteBuffer})
    {
        if (*buffer)
            SDL_ReleaseGPUBuffer(device, *buffer);
        *buffer = nullptr;
    }
    m_keptBonesCapacity = m_paletteCapacity = 0u;
    m_moved = false;
    g_movedReady.store(false, std::memory_order_release);
    for (SDL_GPUShader *&shader : m_movedVertex)
    {
        if (shader)
            SDL_ReleaseGPUShader(device, shader);
        shader = nullptr;
    }
    m_keptBuffer = nullptr;
    m_keptCapacity = m_keptUsed = 0u;
    m_keptAt.clear();
    if (m_meshTransfer)
        SDL_ReleaseGPUTransferBuffer(device, m_meshTransfer);
    m_meshVertex = nullptr;
    m_dualSource = false;
    m_white = nullptr;
    m_vertexBuffer = m_indexBuffer = nullptr;
    m_meshTransfer = nullptr;
    m_vertexCapacity = m_indexCapacity = m_transferCapacity = 0u;
    m_meshFailed = false;
}
} // namespace dq8::gfx::native
