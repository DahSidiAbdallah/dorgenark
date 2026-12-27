// The grass of the new look (Rogue Galaxy: added): what of the scene is ground with grass, the
// clumps made of it, and their drawing. The sums: grass_logic.h; the blades: shaders/grass.vert.

#include "gfx/prepared.h"
#include "gfx/native/native_pipeline.h"
#include "gfx/native/surface_logic.h"
#include "gfx/backends/sdlgpu/sdlgpu_window.h"

#include "grass.vert.spv.h"
#include "grass.frag.spv.h"
#include "grass.frag.surface.spv.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dq8::gfx::native
{
namespace
{
constexpr uint32_t kSlots = 320u, kMostMade = 12u; // tiles kept, and made in one frame
constexpr uint32_t kSlotBytes = logic::kMostPlants * uint32_t(sizeof(logic::Clump));
constexpr uint32_t kVerticesNear = 45u, kVerticesFar = 27u; // five blades, or three

struct GrassUniforms
{
    float clip[16];
    float viewport[16];
    float target[4];
    float depthRow[4];
    float fog[4];
    float eye[4];
    float shape[4];
    float tint[4];
    float wind[4];
    float side[4];
    float standing[logic::kMostStanding][4];
};
static_assert(sizeof(GrassUniforms) == (32u + 32u + 4u * logic::kMostStanding) * 4u, "the shader's block, in order");
struct GrassPixel
{
    float fogColour[4];
    float flags[4];
};

using Clock = std::chrono::steady_clock;
float millis(Clock::time_point since) { return std::chrono::duration<float, std::milli>(Clock::now() - since).count(); }

} // namespace

// Reversed depth (w - z) / 2, as native_meshes.cpp clipAndDepth has it for a model that is the world.
void Renderer::worldPlacing(const Camera &camera, float clip[16], float depthRow[4])
{
    double whole[16];
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
        {
            whole[r * 4 + c] = 0.0;
            for (int k = 0; k < 4; ++k)
                whole[r * 4 + c] += double(camera.view[r * 4 + k]) * double(camera.projection[k * 4 + c]);
            clip[r * 4 + c] = float(whole[r * 4 + c]);
        }
    for (int r = 0; r < 4; ++r)
        depthRow[r] = float((whole[r * 4 + 3] - whole[r * 4 + 2]) * 0.5);
}

bool Renderer::groundPicture(const Image &img, const Material &m, logic::GroundPicture &picture) const
{
    picture.texels = img.texels;
    picture.width = img.width;
    picture.height = img.height;
    if (!img.texels)
        return false;
    if (img.format == PixelFormat::Index8)
    {
        const auto p = m_palettes.find(m.palette ? m.palette : img.palette);
        if (p == m_palettes.end() || !p->second.texels)
            return false;
        picture.palette = p->second.texels;
        picture.entries = p->second.width;
    }
    else if (img.format != PixelFormat::Rgba8)
        return false;
    picture.wrap[0] = m.wrapU ? m.wrapU : uint8_t(m.clampU);
    picture.wrap[1] = m.wrapV ? m.wrapV : uint8_t(m.clampV);
    std::copy_n(m.regionU, 2, picture.region[0]);
    std::copy_n(m.regionV, 2, picture.region[1]);
    picture.alpha = m.textureAlpha;
    return true;
}

// The mean colour of a ground's picture, white where it cannot be looked at. The game may show a place
// by night with other pictures or palettes: the clumps go by how much this changes.
std::array<float, 3> Renderer::groundMean(const Image &img, const Material &m)
{
    logic::GroundPicture picture;
    if (!groundPicture(img, m, picture))
        return {1.0f, 1.0f, 1.0f};
    const std::pair<const void *, const void *> key{picture.texels.get(), picture.palette.get()};
    if (const auto known = m_groundMeans.find(key); known != m_groundMeans.end())
        return known->second.colour;
    if (m_groundMeans.size() > 400u)
        m_groundMeans.clear();
    const std::array<float, 3> colour = picture.mean();
    m_groundMeans.emplace(key, GroundMean{std::move(picture), colour});
    return colour;
}

// Looked at once: level all over it is ground; else, with holes where its own triangles have the
// texture, cards of leaves; else a wall or a pot that shares the texture with some.
uint8_t Renderer::leafPiece(const MeshDraw &d, const Image &img)
{
    if (d.ownCount() < 3u)
        return 0u;
    const uint32_t whole = d.whole ? d.whole : uint32_t(d.vertices.size());
    const Vertex *const own = d.own();
    uint64_t key = 0xcbf29ce484222325ull ^ whole ^ uint64_t(d.material.texture) << 32;
    const auto mix = [&](float value) {
        uint32_t word;
        std::memcpy(&word, &value, 4);
        key = (key ^ word) * 0x100000001b3ull;
        key ^= key >> 29;
    };
    for (size_t k = 0; k < 3u; ++k)
        for (int i = 0; i < 3; ++i)
            mix(own[k].position[i]);
    for (int i = 4; i < 7; ++i)
        mix(d.model[i]);
    if (const auto known = m_leafPieces.find(key); known != m_leafPieces.end())
        return known->second;
    logic::GroundPicture picture;
    if (!groundPicture(img, d.material, picture))
        return 0u;
    const float width = d.material.textureWidth ? float(d.material.textureWidth) : float(img.width);
    const float height = d.material.textureHeight ? float(d.material.textureHeight) : float(img.height);
    int triangles = 0, level = 0, looked = 0, holes = 0;
    const auto take = [&](const std::vector<uint32_t> &indices, size_t first) {
        for (size_t t = first; t + 3u <= indices.size() && triangles < 64; t += 3u)
        {
            const Vertex *v[3];
            bool good = true;
            for (int k = 0; k < 3; ++k)
            {
                const uint32_t at = indices[t + size_t(k)] - d.ownFirst;
                good = good && at < whole;
                v[k] = own + (good ? at : 0u);
            }
            if (!good)
                continue;
            float e[2][3], n[3];
            for (int k = 0; k < 2; ++k)
                for (int i = 0; i < 3; ++i)
                {
                    e[k][i] = 0.0f;
                    for (int j = 0; j < 3; ++j)
                        e[k][i] += (v[k + 1]->position[j] - v[0]->position[j]) * d.model[j * 4 + i];
                }
            for (int i = 0; i < 3; ++i)
                n[i] = e[0][(i + 1) % 3] * e[1][(i + 2) % 3] - e[0][(i + 2) % 3] * e[1][(i + 1) % 3];
            const float size = std::hypot(n[0], n[1], n[2]);
            if (!(size > 0.0f))
                continue;
            ++triangles;
            level += std::fabs(n[1]) > 0.8f * size;
            static constexpr float kAt[4][3] = {{0.34f, 0.33f, 0.33f}, {0.7f, 0.15f, 0.15f}, {0.15f, 0.7f, 0.15f}, {0.15f, 0.15f, 0.7f}};
            for (const float *w : kAt)
            {
                const float uv[2] = {w[0] * v[0]->uv[0] + w[1] * v[1]->uv[0] + w[2] * v[2]->uv[0],
                                     w[0] * v[0]->uv[1] + w[1] * v[1]->uv[1] + w[2] * v[2]->uv[1]};
                ++looked;
                holes += picture.about(uv[0] * width, uv[1] * height)[3] < 0.5f;
            }
        }
    };
    take(d.indices, d.whole ? d.cutIndices : 0u);
    take(d.away, 0u);
    if (triangles == 0)
        return 0u; // all of it cut by the picture's edges: another time
    if (m_leafPieces.size() > 20000u)
        m_leafPieces.clear();
    return m_leafPieces[key] = level * 10 >= triangles * 9 ? kLeafLawn : holes * 12 >= looked ? kLeafCards : 0u;
}

// A piece of the place is looked at once, when it has stood still for a while; `key` as
// rememberCeilings has it.
void Renderer::gatherGrass(size_t last, Id depthTarget, const float eye[3])
{
    const uint64_t now = m_meshCounts.frames;
    if (now % 4u != 0u)
        return;
    if (now % 256u == 0u)
        m_grassSeen.sweep(now / 4u);
    const auto start = Clock::now();
    bool late = false;
    float then[3] = {}, light[3] = {};
    for (size_t n = 0; n < last; ++n)
    {
        const MeshDraw &d = m_frameMeshes[n];
        const Material &m = d.material;
        if (!d.scenery || !d.hasModel || d.palette || d.depthTarget != depthTarget || m.texture == 0u || d.ownCount() < 4u ||
            (m.blending && !(m.srcFactor == BlendFactor::SrcAlpha && m.dstFactor == BlendFactor::InvSrcAlpha)))
            continue;
        const auto image = m_images.find(m.texture);
        if (image == m_images.end() || !image->second.texels)
            continue;
        const Image &img = image->second;
        // Cards and crowns: grass grows under them. A lawn that shares its texture with some is ground.
        const uint8_t leaf = img.kind == logic::kKindLeaves ? leafPiece(d, img) : 0u;
        if (leaf == kLeafCards)
            continue;
        const uint32_t whole = d.whole ? d.whole : uint32_t(d.vertices.size());
        const Vertex *const own = d.own();
        const bool wall = img.kind == logic::kKindOldWall, mossy = wall || img.kind == logic::kKindMossy;
        const bool ground = mossy || img.kind == logic::kKindGrass || img.kind == logic::kKindLeaves; // other colours grow none
        // The same ground under another picture, by night, is not looked at again: the clumps on it change with it.
        uint64_t key = 0xcbf29ce484222325ull ^ whole ^ (ground ? uint64_t(m.blending) + 1u : uint64_t(m.texture) + 2u) << 32;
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
        std::array<float, 3> mean{};
        if (ground)
        {
            mean = groundMean(img, m);
            // Whether the light painted on it has changed since the clumps took theirs.
            if (const auto it = m_grassLight.find(key); it != m_grassLight.end())
                for (int i = 0; i < 3; ++i)
                {
                    then[i] += it->second[i];
                    for (size_t k = 0; k < 4u; ++k)
                        light[i] += own[k].color[i] * mean[i];
                }
            if (m.fog)
            {
                std::copy_n(d.fog, 4, m_grassFog);
                for (int i = 0; i < 3; ++i)
                    m_grassFogColour[i] = float(d.fogColor[i]) / 255.0f;
            }
            m_grassFogged = m.fog;
        }
        // New ones a few a frame, as the game loads a place's next part: the rest are asked about again.
        if (n % 16u == 0u && millis(start) > (m_grassTiles.empty() ? 6.0f : 1.0f))
            late = true;
        if (!m_grassSeen.wants(key, now / 4u, late))
            continue;
        if (ground)
        {
            std::array<float, 3> &sum = m_grassLight[key];
            for (int i = 0; i < 3; ++i)
            {
                sum[i] = 0.0f;
                for (size_t k = 0; k < 4u; ++k)
                    sum[i] += own[k].color[i] * mean[i];
            }
        }
        logic::GroundPicture picture;
        if (!groundPicture(img, m, picture))
            continue;
        const uint32_t from = m_grassGround.picture(std::move(picture));
        const float width = m.textureWidth ? float(m.textureWidth) : float(img.width);
        const float height = m.textureHeight ? float(m.textureHeight) : float(img.height);
        m_grassCorners.clear();
        for (uint32_t k = 0; k < whole; ++k)
        {
            const Vertex &v = own[k];
            logic::GroundCorner c;
            for (int i = 0; i < 3; ++i)
                c.at[i] = v.position[0] * d.model[i] + v.position[1] * d.model[4 + i] + v.position[2] * d.model[8 + i] + d.model[12 + i];
            c.uv[0] = v.uv[0] * width;
            c.uv[1] = v.uv[1] * height;
            for (int i = 0; i < 4; ++i)
                c.colour[i] = uint8_t(std::clamp(v.color[i], 0.0f, 255.0f));
            m_grassCorners.push_back(c);
        }
        const auto what = wall                                ? logic::GrassGround::OldWall
                          : mossy                             ? logic::GrassGround::Mossy
                          : ground                            ? logic::GrassGround::Grass
                          : img.kind == logic::kKindWater ? logic::GrassGround::Water
                                                              : logic::GrassGround::Over;
        // How far the camera is from its plane, to the side its corners' order gives; 0 when edge on.
        const auto facing = [&](const logic::GroundCorner *const c) {
            float e[2][3], to[3];
            for (int i = 0; i < 3; ++i)
            {
                e[0][i] = c[1].at[i] - c[0].at[i];
                e[1][i] = c[2].at[i] - c[0].at[i];
                to[i] = eye[i] - c[0].at[i];
            }
            const float n[3] = {e[0][1] * e[1][2] - e[0][2] * e[1][1], e[0][2] * e[1][0] - e[0][0] * e[1][2], e[0][0] * e[1][1] - e[0][1] * e[1][0]};
            const float off = n[0] * to[0] + n[1] * to[1] + n[2] * to[2], size = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            return size < 1.0e-3f || std::fabs(off) < size ? 0 : off > 0.0f ? 1 : -1;
        };
        const auto take = [&](const std::vector<uint32_t> &indices, size_t first, bool drawn) {
            for (size_t t = first; t + 3u <= indices.size(); t += 3u)
            {
                const uint32_t a = indices[t] - d.ownFirst, b = indices[t + 1u] - d.ownFirst, c = indices[t + 2u] - d.ownFirst;
                if (a >= whole || b >= whole || c >= whole)
                    continue;
                const logic::GroundCorner corners[3] = {m_grassCorners[a], m_grassCorners[b], m_grassCorners[c]};
                const int front = ground ? logic::frontOf(d.facesBy, d.strip, c) : 0;
                if (drawn && front != 0) // what is drawn faces the camera: RG_GRASS_LOG tells if not
                    if (const int seen = facing(corners); seen != 0)
                        ++m_grassFronts[seen == front];
                m_grassGround.add(corners, from, what, m.blending, uint32_t(n), front);
            }
        };
        take(d.indices, d.whole ? d.cutIndices : 0u, true);
        take(d.away, 0u, false);
        // Which pictures look green in the place and are on no list (materials/living.txt).
        if (static const bool told = std::getenv("RG_KIND_LOG") != nullptr; told)
        {
            logic::GroundPicture seen;
            groundPicture(img, m, seen);
            int green[2] = {}, asked[2] = {};
            for (size_t t = d.whole ? d.cutIndices : 0u; t + 3u <= d.indices.size(); t += 3u)
            {
                const logic::GroundCorner *c[3] = {};
                for (size_t k = 0; k < 3u; ++k)
                    if (const uint32_t at = d.indices[t + k] - d.ownFirst; at < whole)
                        c[k] = &m_grassCorners[at];
                if (!c[0] || !c[1] || !c[2])
                    continue;
                float e[2][3];
                for (int k = 0; k < 2; ++k)
                    for (int i = 0; i < 3; ++i)
                        e[k][i] = c[k + 1]->at[i] - c[0]->at[i];
                const float up = std::fabs(e[0][2] * e[1][0] - e[0][0] * e[1][2]);
                const int steep = std::hypot(e[0][1] * e[1][2] - e[0][2] * e[1][1], e[0][0] * e[1][1] - e[0][1] * e[1][0]) > up;
                for (int most = 0; most < 3; ++most)
                {
                    float own[3] = {}, uv[2] = {};
                    for (int k = 0; k < 3; ++k)
                    {
                        const float w = k == most ? 0.6f : 0.2f;
                        for (int i = 0; i < 3; ++i)
                            own[i] += w * float(c[k]->colour[i]) / 128.0f;
                        for (int i = 0; i < 2; ++i)
                            uv[i] += w * c[k]->uv[i];
                    }
                    const auto texel = seen.about(uv[0], uv[1]);
                    ++asked[steep];
                    green[steep] += texel[3] > 0.5f && logic::grassy(texel[0] * own[0], texel[1] * own[1], texel[2] * own[2]) > 0.4f;
                }
            }
            if (asked[0] + asked[1] > 0)
                std::fprintf(stderr, "[green] texture %u level %d of %d steep %d of %d\n", unsigned(m.texture), green[0], asked[0], green[1], asked[1]);
        }
    }
    for (int i = 0; i < 3; ++i)
        if (then[i] > 1.0f)
            m_grassTint[i] += (std::clamp(light[i] / then[i], 0.0f, 2.0f) - m_grassTint[i]) * 0.35f;
}

// People and monsters near enough to bend it: where their feet are, by some of their corners.
void Renderer::whoStands(size_t last, Id depthTarget, const float eye[3])
{
    m_grassStanding.clear();
    for (size_t n = 0; n < last; ++n)
    {
        const MeshDraw &d = m_frameMeshes[n];
        const Material &m = d.material;
        if (d.scenery || !d.hasModel || d.depthTarget != depthTarget || !m.depthWrite || (m.blending && m.dstFactor != BlendFactor::InvSrcAlpha) ||
            m_maxAlpha[n] < 64u || d.ownCount() < 3u || (d.palette && (!d.kept || d.kept->bones.empty())))
            continue;
        const size_t count = d.ownCount(), step = std::max<size_t>(count / 16u, 1u);
        float low[3] = {1e9f, 1e9f, 1e9f}, high[3] = {-1e9f, -1e9f, -1e9f};
        const Vertex *const own = d.own();
        for (size_t k = 0; k < count; k += step)
        {
            const float *p = own[k].position;
            float moved[3];
            if (d.palette)
            {
                if (d.ownFirst + k >= d.kept->bones.size())
                    break;
                const VertexBones &b = d.kept->bones[d.ownFirst + k];
                moved[0] = moved[1] = moved[2] = 0.0f;
                for (int j = 0; j < 4; ++j)
                    if (b.weight[j] != 0.0f && b.at[j] + 3u < 256u)
                        for (int i = 0; i < 3; ++i)
                            moved[i] += b.weight[j] * (p[0] * d.palette->rows[b.at[j]][i] + p[1] * d.palette->rows[b.at[j] + 1u][i] +
                                                       p[2] * d.palette->rows[b.at[j] + 2u][i] + d.palette->rows[b.at[j] + 3u][i]);
                p = moved;
            }
            for (int i = 0; i < 3; ++i)
            {
                const float w = p[0] * d.model[i] + p[1] * d.model[4 + i] + p[2] * d.model[8 + i] + d.model[12 + i];
                low[i] = std::min(low[i], w);
                high[i] = std::max(high[i], w);
            }
        }
        const float x = 0.5f * (low[0] + high[0]) - eye[0], z = 0.5f * (low[2] + high[2]) - eye[2];
        // Not what is far, nor what is as big as a ship.
        if (!(x * x + z * z < 700.0f * 700.0f) || high[0] - low[0] > 300.0f || high[2] - low[2] > 300.0f)
            continue;
        logic::addStanding(m_grassStanding, low, high);
    }
    logic::nearestStanding(m_grassStanding, eye);
}

// The same people, for the shadows they throw by a fire (scene_finish.frag byFire).
void Renderer::peopleByFires(size_t last, Id depthTarget)
{
    for (size_t n = 0; n < last; ++n)
    {
        const MeshDraw &d = m_frameMeshes[n];
        const auto it = d.scenery && d.hasModel && d.depthTarget == depthTarget ? m_cameras.find(d.camera) : m_cameras.end();
        if (it == m_cameras.end())
            continue;
        const float *v = it->second.view;
        float eye[3];
        for (int i = 0; i < 3; ++i)
            eye[i] = -(v[12] * v[i * 4] + v[13] * v[i * 4 + 1] + v[14] * v[i * 4 + 2]);
        whoStands(last, depthTarget, eye);
        const int count = std::min(int(m_grassStanding.size()), kFirePeople);
        for (int k = 0; k < count; ++k)
        {
            const logic::Standing &s = m_grassStanding[size_t(k)];
            const float at[4] = {s.at[0], s.at[2], s.at[1], s.wide};
            std::copy_n(at, 4, g_firePeople[k]);
        }
        g_firePeopleCount = count;
        return;
    }
}

bool Renderer::grassReady(SDL_GPUDevice *device)
{
    if (m_grassFailed)
        return false;
    if (m_grassPipelines[0] && m_grassPipelines[1] && m_grassPipelines[2] && m_grassClumps && m_grassTransfer)
        return true;
    SDL_GPUShaderCreateInfo shader{};
    shader.entrypoint = "main";
    shader.format = SDL_GPU_SHADERFORMAT_SPIRV;
    shader.code = reinterpret_cast<const uint8_t *>(kGrassVertSpirv);
    shader.code_size = sizeof(kGrassVertSpirv);
    shader.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    shader.num_uniform_buffers = 1u;
    SDL_GPUShader *const vertex = prepared::shader(device, &shader);
    shader.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    shader.code = reinterpret_cast<const uint8_t *>(kGrassFragSpirv);
    shader.code_size = sizeof(kGrassFragSpirv);
    SDL_GPUShader *const picture = prepared::shader(device, &shader);
    shader.code = reinterpret_cast<const uint8_t *>(kGrassSurfaceFragSpirv);
    shader.code_size = sizeof(kGrassSurfaceFragSpirv);
    SDL_GPUShader *const surface = prepared::shader(device, &shader);
    if (vertex && picture && surface)
    {
        SDL_GPUVertexBufferDescription buffer{};
        buffer.pitch = sizeof(logic::Clump);
        buffer.input_rate = SDL_GPU_VERTEXINPUTRATE_INSTANCE;
        const SDL_GPUVertexAttribute attributes[4] = {
            {0u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, uint32_t(offsetof(logic::Clump, at))},
            {1u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, uint32_t(offsetof(logic::Clump, colour))},
            {2u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, uint32_t(offsetof(logic::Clump, seed))},
            {3u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_BYTE4_NORM, uint32_t(offsetof(logic::Clump, normal))},
        };
        SDL_GPUColorTargetDescription colors[2]{};
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vertex;
        info.vertex_input_state = {&buffer, 1u, attributes, 4u};
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        info.depth_stencil_state.enable_depth_test = true;
        info.target_info.color_target_descriptions = colors;
        info.target_info.has_depth_stencil_target = true;
        info.target_info.depth_stencil_format = m_depthFormat;
        // Into the scene, whose alpha stays as the game left it; then the surface pass's one or two pictures.
        for (int which = 0; which < 3; ++which)
        {
            info.fragment_shader = which == 0 ? picture : surface;
            colors[0].format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            colors[0].blend_state.enable_color_write_mask = which == 0;
            colors[0].blend_state.color_write_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
            colors[1].format = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
            info.target_info.num_color_targets = which == 2 ? 2u : 1u;
            info.depth_stencil_state.enable_depth_write = which == 0;
            info.depth_stencil_state.compare_op = which == 0 ? SDL_GPU_COMPAREOP_GREATER_OR_EQUAL : SDL_GPU_COMPAREOP_EQUAL; // reversed
            if (!m_grassPipelines[which])
                m_grassPipelines[which] = prepared::pipeline(device, &info, "grass");
        }
    }
    for (SDL_GPUShader *s : {vertex, picture, surface})
        if (s)
            SDL_ReleaseGPUShader(device, s);
    if (!m_grassClumps)
    {
        SDL_GPUBufferCreateInfo info{};
        info.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
        info.size = kSlots * kSlotBytes;
        m_grassClumps = SDL_CreateGPUBuffer(device, &info);
    }
    if (!m_grassTransfer)
    {
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = kMostMade * kSlotBytes;
        m_grassTransfer = SDL_CreateGPUTransferBuffer(device, &info);
    }
    m_grassFailed = !m_grassPipelines[0] || !m_grassPipelines[1] || !m_grassPipelines[2] || !m_grassClumps || !m_grassTransfer;
    if (m_grassFailed)
        std::fprintf(stderr, "[native-pipeline] no grass: %s\n", SDL_GetError());
    return !m_grassFailed;
}

// The clumps of the squares near the eye, made a few a frame and kept on the GPU.
void Renderer::growGrass(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, const float eye[3], float reach)
{
    const uint64_t now = m_meshCounts.frames;
    struct Wanted
    {
        float far;
        int32_t x, z;
    };
    static std::vector<Wanted> wanted;
    wanted.clear();
    m_grassGround.eachTile(eye[0], eye[2], reach + logic::kTile, [&](int32_t x, int32_t z, bool changed) {
        const float dx = std::max(std::fabs((float(x) + 0.5f) * logic::kTile - eye[0]) - 0.5f * logic::kTile, 0.0f);
        const float dz = std::max(std::fabs((float(z) + 0.5f) * logic::kTile - eye[2]) - 0.5f * logic::kTile, 0.0f);
        const float far = std::hypot(dx, dz);
        if (far > reach + logic::kTile)
            return;
        const auto it = m_grassTiles.find(logic::GrassGround::keyOf(x, z));
        if (it != m_grassTiles.end())
            it->second.last = now;
        if (changed || it == m_grassTiles.end())
            wanted.push_back({far, x, z});
    });
    if (wanted.empty())
        return;
    std::sort(wanted.begin(), wanted.end(), [](const Wanted &a, const Wanted &b) { return a.far < b.far; });
    const auto start = Clock::now();
    // Just come here: more at once, behind the fade.
    const float most = wanted.size() > 24u ? 3.0f : 0.7f;
    struct Made
    {
        uint32_t slot, count;
    };
    std::vector<Made> made;
    uint8_t *to = nullptr;
    for (const Wanted &w : wanted)
    {
        if (made.size() == kMostMade || (!made.empty() && millis(start) > most))
            break;
        const uint64_t key = logic::GrassGround::keyOf(w.x, w.z);
        auto it = m_grassTiles.find(key);
        if (it == m_grassTiles.end())
        {
            uint32_t slot = uint32_t(m_grassTiles.size());
            if (slot >= kSlots)
            {
                // The place of the one longest out of reach.
                auto old = m_grassTiles.end();
                for (auto k = m_grassTiles.begin(); k != m_grassTiles.end(); ++k)
                    if (k->second.last != now && (old == m_grassTiles.end() || k->second.last < old->second.last))
                        old = k;
                if (old == m_grassTiles.end())
                    break;
                slot = old->second.slot;
                m_grassTiles.erase(old);
            }
            it = m_grassTiles.emplace(key, GrassTile{}).first;
            it->second.slot = slot;
        }
        const std::vector<logic::Clump> clumps = m_grassGround.plants(w.x, w.z);
        m_grassGround.madeAt(w.x, w.z);
        GrassTile &tile = it->second;
        tile.last = now;
        tile.count = uint32_t(clumps.size());
        tile.low = 1e9f;
        tile.high = -1e9f;
        tile.butterflies = false;
        int tallest = -1;
        for (const logic::Clump &c : clumps)
        {
            if (int(c.colour[3]) > tallest && c.seed[3] == logic::kBlades)
            {
                tallest = c.colour[3];
                std::copy_n(c.at, 3, tile.spot);
                std::copy_n(c.colour, 3, tile.colour);
                tile.butterflies = true;
            }
            tile.low = std::min(tile.low, c.at[1]);
            tile.high = std::max(tile.high, c.at[1]);
        }
        if (clumps.empty())
            continue;
        if (!to && !(to = static_cast<uint8_t *>(SDL_MapGPUTransferBuffer(device, m_grassTransfer, true))))
        {
            tile.count = 0u;
            break;
        }
        std::memcpy(to + made.size() * kSlotBytes, clumps.data(), clumps.size() * sizeof(logic::Clump));
        made.push_back({tile.slot, tile.count});
    }
    static const bool log = std::getenv("RG_GRASS_LOG") != nullptr;
    if (static int told = 0; log && told++ % 121 == 0)
        std::fprintf(stderr, "[grass] %zu squares wanted, the first %d,%d at %.0f; %zu made in %.2f ms\n", wanted.size(), wanted[0].x, wanted[0].z,
                     wanted[0].far, made.size(), millis(start));
    if (!to)
        return;
    SDL_UnmapGPUTransferBuffer(device, m_grassTransfer);
    SDL_GPUCopyPass *const copy = SDL_BeginGPUCopyPass(commands);
    for (size_t i = 0; i < made.size(); ++i)
    {
        const SDL_GPUTransferBufferLocation source{m_grassTransfer, uint32_t(i) * kSlotBytes};
        const SDL_GPUBufferRegion region{m_grassClumps, made[i].slot * kSlotBytes, made[i].count * uint32_t(sizeof(logic::Clump))};
        SDL_UploadToGPUBuffer(copy, &source, &region, false);
    }
    SDL_EndGPUCopyPass(copy);
}

// Into the scene, once its solid things are drawn and before anything is worked out from its
// depth. `scale`: host pixels to a game pixel.
bool Renderer::drawGrass(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, size_t last, Id depthTarget, SDL_GPUTexture *color,
                         SDL_GPUTexture *depth, float targetW, float targetH, uint32_t scale)
{
    m_grassDrawn.clear();
    // The living world asks where the ground is, grass or none.
    if (m_look.grass <= 0 && m_look.living <= 0)
    {
        if (!m_grassTiles.empty() || !m_grassGround.barren())
            forgetGrass();
        return false;
    }
    const Camera *camera = nullptr;
    for (size_t n = 0; n < last && !camera; ++n)
        if (const MeshDraw &d = m_frameMeshes[n]; d.scenery && d.hasModel && d.depthTarget == depthTarget)
            if (const auto it = m_cameras.find(d.camera); it != m_cameras.end())
                camera = &it->second;
    if (!camera || !grassReady(device))
        return false;
    const auto start = Clock::now();
    const float *v = camera->view;
    float eye[3];
    for (int i = 0; i < 3; ++i)
        eye[i] = -(v[12] * v[i * 4] + v[13] * v[i * 4 + 1] + v[14] * v[i * 4 + 2]);
    const uint32_t place = g_placeNow.load(std::memory_order_relaxed);
    const bool trip = tripMade(m_grassTrips);
    if (trip || logic::anotherPlace(m_grassPlace, place, std::hypot(eye[0] - m_grassEye[0], eye[1] - m_grassEye[1], eye[2] - m_grassEye[2])))
        forgetGrass();
    m_grassPlace = place;
    std::copy_n(eye, 3, m_grassEye);
    gatherGrass(last, depthTarget, eye);
    const float gathering = millis(start);
    if (m_grassGround.barren() || m_look.grass <= 0)
        return false;
    static constexpr float kReach[5] = {0.0f, 500.0f, 700.0f, 900.0f, 1300.0f}, kMany[5] = {0.0f, 0.22f, 0.45f, 0.75f, 1.0f};
    const int wanted = std::clamp(m_look.grass, 1, 4);
    const float reach = kReach[wanted] * std::clamp(lookTune(LookTune::GrassFar), 0.2f, 1.5f);
    const float level = std::clamp(kMany[wanted] * lookTune(LookTune::GrassMany), 0.0f, 1.0f);
    growGrass(device, commands, eye, reach);
    const float growing = millis(start) - gathering;

    GrassUniforms u{};
    worldPlacing(*camera, u.clip, u.depthRow);
    // The squares that show, the nearest first: what they hide costs nothing after.
    struct Shown
    {
        float far;
        uint32_t slot, clumps, vertices;
    };
    static std::vector<Shown> shown;
    shown.clear();
    uint64_t clumps = 0u;
    for (const auto &[key, tile] : m_grassTiles)
    {
        if (tile.count == 0u)
            continue;
        const float middle[3] = {(float(int32_t(uint32_t(key >> 32))) + 0.5f) * logic::kTile, 0.5f * (tile.low + tile.high) + 4.0f,
                                 (float(int32_t(uint32_t(key))) + 0.5f) * logic::kTile};
        const float round = std::sqrt(0.5f * logic::kTile * logic::kTile + 0.25f * (tile.high - tile.low) * (tile.high - tile.low)) + 14.0f;
        const float far = std::max(std::hypot(middle[0] - eye[0], middle[1] - eye[1], middle[2] - eye[2]) - round, 0.0f);
        const uint32_t count = logic::clumpsShown(tile.count, level, far, reach);
        if (count == 0u)
            continue;
        // Off a side of the picture, or behind it.
        float c[4];
        for (int i = 0; i < 4; ++i)
            c[i] = middle[0] * u.clip[i] + middle[1] * u.clip[4 + i] + middle[2] * u.clip[8 + i] + u.clip[12 + i];
        bool off = c[3] < -round;
        for (int axis = 0; axis < 2 && !off; ++axis)
            for (const float sign : {-1.0f, 1.0f})
            {
                float side[3];
                for (int i = 0; i < 3; ++i)
                    side[i] = u.clip[i * 4 + 3] + sign * u.clip[i * 4 + axis];
                off = off || c[3] + sign * c[axis] < -round * std::hypot(side[0], side[1], side[2]);
            }
        if (off)
            continue;
        shown.push_back({far, tile.slot, count, far < 290.0f ? kVerticesNear : kVerticesFar});
        clumps += count;
    }
    static const bool log = std::getenv("RG_GRASS_LOG") != nullptr;
    if (static int told = 0; log && told++ % 121 == 0)
        std::fprintf(stderr, "[grass] %zu triangles of ground, %zu squares, %zu shown, %llu clumps, %zu stand in it, %.2f + %.2f + %.2f ms; fronts right %u wrong %u\n",
                     m_grassGround.triangles(), m_grassTiles.size(), shown.size(), (unsigned long long)clumps, m_grassStanding.size(), gathering, growing, millis(start) - gathering - growing, m_grassFronts[1], m_grassFronts[0]);
    if (shown.empty())
        return false;
    std::sort(shown.begin(), shown.end(), [](const Shown &a, const Shown &b) { return a.far < b.far; });
    whoStands(last, depthTarget, eye);

    std::copy_n(camera->viewport, 16, u.viewport);
    u.target[0] = targetW;
    u.target[1] = targetH;
    u.target[3] = 0.5f / float(std::max(scale, 1u));
    std::copy_n(m_grassFog, 4, u.fog);
    std::copy_n(eye, 3, u.eye);
    // A whole number of every wave in it, so its start over does not show.
    u.eye[3] = float(double(SDL_GetTicks() % 628319u) * 0.001);
    u.shape[0] = lookTune(LookTune::GrassHeight);
    u.shape[1] = level;
    u.shape[2] = reach;
    u.shape[3] = lookTune(LookTune::GrassWind);
    std::copy_n(m_grassTint, 3, u.tint);
    u.tint[3] = std::fabs(camera->projection[5] * camera->viewport[5]) * float(scale);
    u.wind[0] = 0.8f;
    u.wind[1] = 0.6f;
    u.wind[2] = float(m_grassStanding.size());
    for (int i = 0; i < 3; ++i)
        u.side[i] = v[i * 4];
    for (size_t i = 0; i < m_grassStanding.size(); ++i)
    {
        std::copy_n(m_grassStanding[i].at, 3, u.standing[i]);
        u.standing[i][3] = m_grassStanding[i].wide;
    }
    m_grassUniforms.resize(sizeof(u));
    std::memcpy(m_grassUniforms.data(), &u, sizeof(u));
    for (const Shown &s : shown)
        m_grassDrawn.push_back({s.slot * logic::kMostPlants, s.clumps, s.vertices});

    SDL_GPUColorTargetInfo into{};
    into.texture = color;
    into.load_op = SDL_GPU_LOADOP_LOAD;
    into.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo against{};
    against.texture = depth;
    against.load_op = SDL_GPU_LOADOP_LOAD;
    against.store_op = SDL_GPU_STOREOP_STORE;
    against.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    against.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass *const pass = SDL_BeginGPURenderPass(commands, &into, 1u, &against);
    if (!pass)
    {
        m_grassDrawn.clear();
        return false;
    }
    const SDL_GPUViewport viewport{0.0f, 0.0f, targetW * float(scale), targetH * float(scale), 0.0f, 1.0f};
    SDL_SetGPUViewport(pass, &viewport);
    grassInto(commands, pass, 0);
    SDL_EndGPURenderPass(pass);
    return true;
}

// The clumps drawGrass chose, into an open pass: 0 the scene, 1 the surface pass, 2 with Surface Detail.
void Renderer::grassInto(SDL_GPUCommandBuffer *commands, SDL_GPURenderPass *pass, int which)
{
    if (m_grassDrawn.empty() || !m_grassPipelines[which])
        return;
    SDL_BindGPUGraphicsPipeline(pass, m_grassPipelines[which]);
    const SDL_GPUBufferBinding buffer{m_grassClumps, 0u};
    SDL_BindGPUVertexBuffers(pass, 0u, &buffer, 1u);
    SDL_PushGPUVertexUniformData(commands, 0u, m_grassUniforms.data(), uint32_t(m_grassUniforms.size()));
    GrassPixel pixel{};
    std::copy_n(m_grassFogColour, 3, pixel.fogColour);
    pixel.fogColour[3] = m_grassFogged ? 1.0f : 0.0f;
    pixel.flags[0] = float(logic::kSurfaceValid | logic::kSurfaceCaster | logic::kindFlags(logic::kKindBlade));
    SDL_PushGPUFragmentUniformData(commands, 0u, &pixel, sizeof(pixel));
    for (const GrassDraw &d : m_grassDrawn)
        SDL_DrawGPUPrimitives(pass, d.vertices, d.clumps, 0u, d.first);
}

void Renderer::forgetGrass()
{
    m_grassGround.clear();
    m_grassSeen.clear();
    m_leafPieces.clear();
    m_grassLight.clear();
    m_groundMeans.clear();
    m_grassTiles.clear();
    m_grassStanding.clear();
    m_grassDrawn.clear();
    std::fill_n(m_grassTint, 3, 1.0f);
    m_grassFogged = false;
}

void Renderer::releaseGrass(SDL_GPUDevice *device)
{
    forgetGrass();
    for (SDL_GPUGraphicsPipeline *&pipeline : m_grassPipelines)
        if (pipeline)
            SDL_ReleaseGPUGraphicsPipeline(device, std::exchange(pipeline, nullptr));
    if (m_grassClumps)
        SDL_ReleaseGPUBuffer(device, std::exchange(m_grassClumps, nullptr));
    if (m_grassTransfer)
        SDL_ReleaseGPUTransferBuffer(device, std::exchange(m_grassTransfer, nullptr));
    m_grassFailed = false;
}

} // namespace dq8::gfx::native
