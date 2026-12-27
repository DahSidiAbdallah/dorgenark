// Birds, butterflies and motes, drawn into the scene (Rogue Galaxy: added): life_logic.h has their
// ways, shaders/life.vert their shapes.

#include "gfx/prepared.h"
#include "gfx/native/life_logic.h"
#include "gfx/native/living_logic.h"
#include "gfx/native/native_pipeline.h"
#include "gfx/backends/sdlgpu/sdlgpu_window.h"

#include "life.vert.spv.h"
#include "life.frag.spv.h"

#include <SDL3/SDL.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace dq8::gfx::native
{
namespace
{
struct LifeUniforms
{
    float clip[16];
    float viewport[16];
    float target[4];
    float depthRow[4];
    float fog[4];
    float eye[4];
    float right[4];
    float down[4];
};
} // namespace

bool Renderer::lifeReady(SDL_GPUDevice *device)
{
    if (m_lifeFailed)
        return false;
    if (m_lifePipeline && m_lifeFlyers && m_lifeTransfer && m_lifeSampler)
        return true;
    SDL_GPUShaderCreateInfo shader{};
    shader.entrypoint = "main";
    shader.format = SDL_GPU_SHADERFORMAT_SPIRV;
    shader.num_uniform_buffers = 1u;
    shader.code = reinterpret_cast<const uint8_t *>(kLifeVertSpirv);
    shader.code_size = sizeof(kLifeVertSpirv);
    shader.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    SDL_GPUShader *const vertex = prepared::shader(device, &shader);
    shader.code = reinterpret_cast<const uint8_t *>(kLifeFragSpirv);
    shader.code_size = sizeof(kLifeFragSpirv);
    shader.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    shader.num_samplers = 1u; // the scene's depth
    SDL_GPUShader *const fragment = prepared::shader(device, &shader);
    if (vertex && fragment && !m_lifePipeline)
    {
        SDL_GPUVertexBufferDescription buffer{};
        buffer.pitch = sizeof(logic::Flyer);
        buffer.input_rate = SDL_GPU_VERTEXINPUTRATE_INSTANCE;
        const SDL_GPUVertexAttribute attributes[3] = {
            {0u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, uint32_t(offsetof(logic::Flyer, at))},
            {1u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, uint32_t(offsetof(logic::Flyer, way))},
            {2u, 0u, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, uint32_t(offsetof(logic::Flyer, colour))},
        };
        SDL_GPUColorTargetDescription color{};
        color.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        color.blend_state.enable_blend = true;
        color.blend_state.src_color_blendfactor = color.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        color.blend_state.dst_color_blendfactor = color.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        color.blend_state.color_blend_op = color.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        color.blend_state.enable_color_write_mask = true;
        color.blend_state.color_write_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vertex;
        info.fragment_shader = fragment;
        info.vertex_input_state = {&buffer, 1u, attributes, 3u};
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        info.target_info.color_target_descriptions = &color;
        info.target_info.num_color_targets = 1u;
        m_lifePipeline = prepared::pipeline(device, &info, "life");
    }
    for (SDL_GPUShader *s : {vertex, fragment})
        if (s)
            SDL_ReleaseGPUShader(device, s);
    if (!m_lifeFlyers)
    {
        SDL_GPUBufferCreateInfo info{};
        info.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
        info.size = uint32_t(logic::kMostFlyers * sizeof(logic::Flyer));
        m_lifeFlyers = SDL_CreateGPUBuffer(device, &info);
    }
    if (!m_lifeTransfer)
    {
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = uint32_t(logic::kMostFlyers * sizeof(logic::Flyer));
        m_lifeTransfer = SDL_CreateGPUTransferBuffer(device, &info);
    }
    if (!m_lifeSampler)
    {
        SDL_GPUSamplerCreateInfo info{};
        info.address_mode_u = info.address_mode_v = info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        m_lifeSampler = SDL_CreateGPUSampler(device, &info);
    }
    m_lifeFailed = !m_lifePipeline || !m_lifeFlyers || !m_lifeTransfer || !m_lifeSampler;
    if (m_lifeFailed)
        std::fprintf(stderr, "[native-pipeline] no birds: %s\n", SDL_GetError());
    return !m_lifeFailed;
}

// After the grass, which says where butterflies are and how high the ground is. No depth of its
// own: what is worked out from the depth sees what is behind them.
void Renderer::drawLife(SDL_GPUDevice *device, SDL_GPUCommandBuffer *commands, size_t last, Id depthTarget, SDL_GPUTexture *color,
                        SDL_GPUTexture *depth, float targetW, float targetH, uint32_t scale)
{
    if (!m_look.birds && !m_look.life && m_look.sparkFires <= 0 && m_look.living <= 0 && !g_firesWanted.load(std::memory_order_relaxed))
        return;
    const Camera *camera = nullptr;
    const MeshDraw *fogged = nullptr;
    for (size_t n = 0; n < last && !(camera && fogged); ++n)
        if (const MeshDraw &d = m_frameMeshes[n]; d.scenery && d.hasModel && d.depthTarget == depthTarget)
            if (const auto it = m_cameras.find(d.camera); it != m_cameras.end())
            {
                camera = &it->second;
                fogged = d.material.fog ? &d : fogged;
            }
    if (!camera || !lifeReady(device))
        return;
    const float *v = camera->view;
    float eye[3];
    for (int i = 0; i < 3; ++i)
        eye[i] = -(v[12] * v[i * 4] + v[13] * v[i * 4 + 1] + v[14] * v[i * 4 + 2]);
    const uint32_t place = g_placeNow.load(std::memory_order_relaxed);
    const bool trip = tripMade(m_lifeTrips);
    if (!m_lifeKnown || trip || logic::anotherPlace(m_lifePlace, place, std::hypot(eye[0] - m_lifeEye[0], eye[1] - m_lifeEye[1], eye[2] - m_lifeEye[2])))
    {
        m_lifeBase = eye[1];
        forgetGlows();
    }
    m_lifeKnown = true;
    m_lifePlace = place;
    std::copy_n(eye, 3, m_lifeEye);
    gatherGlows(last, depthTarget, eye);
    if (m_look.living > 0)
        placeLight(last, depthTarget);
    const double seconds = double(SDL_GetTicks()) * 0.001;
    const float many = std::clamp(lookTune(LookTune::Life) * m_look.lifeMany, 0.0f, 2.0f);
    static std::vector<logic::Flyer> all;
    all.clear();
    if (m_look.birds)
        logic::birds(eye, m_lifeBase, seconds, many, all);
    if (m_look.life)
    {
        for (const auto &[key, tile] : m_grassTiles)
            if (tile.butterflies && tile.count > 60u && float(uint32_t(key * 0x9E3779B97F4A7C15ull >> 40) & 255u) / 255.0f < 0.30f * many &&
                std::hypot(tile.spot[0] - eye[0], tile.spot[2] - eye[2]) < 520.0f)
                logic::butterfly(tile.spot, uint32_t(key * 0x9E3779B97F4A7C15ull >> 32), eye, m_grassStanding, seconds, all);
        logic::motes(eye, seconds, many, all);
        // What the place is made of says what the wind carries: looked at now and then.
        if (!m_airKnown || m_meshCounts.frames % 64u == 0u || m_airPlace != place)
        {
            size_t cards = 0u, sands = 0u, scenery = 0u;
            for (size_t n = 0; n < last; ++n)
                if (const MeshDraw &d = m_frameMeshes[n]; d.scenery && d.hasModel && d.depthTarget == depthTarget)
                    if (const auto it = m_images.find(d.material.texture); it != m_images.end())
                    {
                        ++scenery;
                        sands += it->second.kind == logic::kKindSand;
                        cards += it->second.kind == logic::kKindLeaves;
                    }
            const float way = !m_airKnown || m_airPlace != place ? 1.0f : 0.25f;
            m_airLeaves += ((cards >= 4u ? 1.0f : 0.0f) - m_airLeaves) * way;
            m_airSand += ((sands * 12u >= scenery && sands > 0u ? 1.0f : 0.0f) - m_airSand) * way;
            m_airKnown = true;
            m_airPlace = place;
        }
        if (m_airLeaves > 0.05f)
        {
            // Of the green next by.
            const GrassTile *next = nullptr;
            for (const auto &[key, tile] : m_grassTiles)
                if (tile.butterflies && (!next || std::hypot(tile.spot[0] - eye[0], tile.spot[2] - eye[2]) < std::hypot(next->spot[0] - eye[0], next->spot[2] - eye[2])))
                    next = &tile;
            const uint8_t plain[3] = {74, 96, 38};
            logic::fallingLeaves(eye, next ? next->colour : plain, seconds, many * m_airLeaves, all);
        }
        if (m_airSand > 0.05f)
            logic::blownSand(eye, seconds, many * m_airSand, all);
    }
    for (int i = 0; i < m_look.sparkFires; ++i)
        logic::sparks(m_look.sparks[i], m_look.sparks[i][3], uint32_t(int32_t(m_look.sparks[i][0]) * 31 + int32_t(m_look.sparks[i][2])) & 0xFFFFu, seconds, all);
    if (m_look.living > 0)
        livingFlyers(eye, seconds, all);
    static const bool log = std::getenv("RG_LIVING_LOG") != nullptr;
    if (static int told = 0; log && told++ % 60 == 0)
    {
        int kinds[16] = {};
        for (const logic::Flyer &f : all)
            ++kinds[f.colour[3] & 15];
        std::fprintf(stderr, "[living] eye %.0f %.0f %.0f feet %.0f %.0f %.0f block %d open %d night %d light %.2f %.2f %.2f, %zu lamps %zu grates %zu lights %zu pools, kinds", eye[0], eye[1], eye[2], m_look.feet[0], m_look.feet[1], m_look.feet[2], m_look.block, int(m_look.hour.open),
                     int(m_look.hour.night), m_airLight[0], m_airLight[1], m_airLight[2], m_lamps.size(), m_grates.size(), m_look.glows.size(), m_look.pools.size());
        for (int i = 0; i < 16; ++i)
            if (kinds[i])
                std::fprintf(stderr, " %d:%d", i, kinds[i]);
        std::fprintf(stderr, "\n");
        // The nearest of each in front, from the picture's middle in shares of the distance.
        for (int kind = 0; kind < 14; ++kind)
        {
            float best = 1.0e9f, at[2] = {}, size = 0.0f, strength = 0.0f;
            int count = 0;
            for (const logic::Flyer &f : all)
                if (f.colour[3] == kind && f.strength > 0.05f)
                {
                    float c[3];
                    for (int i = 0; i < 3; ++i)
                        c[i] = f.at[0] * v[i] + f.at[1] * v[4 + i] + f.at[2] * v[8 + i] + v[12 + i];
                    if (c[2] < 10.0f || std::fabs(c[0]) > 0.6f * c[2] || std::fabs(c[1]) > 0.34f * c[2])
                        continue;
                    ++count;
                    if (c[2] < best)
                        best = c[2], at[0] = c[0] / c[2], at[1] = c[1] / c[2], size = f.size, strength = f.strength;
                }
            if (count)
                std::fprintf(stderr, "[flyers] kind %d: %d in view, the nearest %.0f off at %.3f %.3f size %.2f strength %.2f\n", kind, count, best, at[0], at[1], size, strength);
        }
    }
    if (all.empty())
        return;
    void *const to = SDL_MapGPUTransferBuffer(device, m_lifeTransfer, true);
    if (!to)
        return;
    const uint32_t bytes = uint32_t(all.size() * sizeof(logic::Flyer));
    std::memcpy(to, all.data(), bytes);
    SDL_UnmapGPUTransferBuffer(device, m_lifeTransfer);
    SDL_GPUCopyPass *const copy = SDL_BeginGPUCopyPass(commands);
    const SDL_GPUTransferBufferLocation source{m_lifeTransfer, 0u};
    const SDL_GPUBufferRegion region{m_lifeFlyers, 0u, bytes};
    SDL_UploadToGPUBuffer(copy, &source, &region, true);
    SDL_EndGPUCopyPass(copy);

    LifeUniforms u{};
    worldPlacing(*camera, u.clip, u.depthRow);
    std::copy_n(camera->viewport, 16, u.viewport);
    u.target[0] = targetW;
    u.target[1] = targetH;
    u.target[3] = 0.5f / float(std::max(scale, 1u));
    std::copy_n(eye, 3, u.eye);
    u.eye[3] = std::fabs(camera->projection[5] * camera->viewport[5]) * float(scale);
    for (int i = 0; i < 3; ++i)
    {
        u.right[i] = v[i * 4];
        u.down[i] = v[i * 4 + 1];
    }
    float pixel[8] = {}, *const fogColour = pixel;
    {
        // How a depth tells how far off it is: by two spots straight ahead.
        double depthAt[2], farAt[2];
        for (int k = 0; k < 2; ++k)
        {
            const double off = k ? 1000.0 : 100.0;
            depthAt[k] = u.depthRow[3];
            farAt[k] = u.clip[15];
            for (int i = 0; i < 3; ++i)
            {
                const double at = double(eye[i]) + off * double(v[i * 4 + 2]);
                depthAt[k] += at * double(u.depthRow[i]);
                farAt[k] += at * double(u.clip[i * 4 + 3]);
            }
        }
        const double by = (depthAt[1] - depthAt[0]) / (farAt[1] - farAt[0]);
        pixel[4] = float(depthAt[0] - by * farAt[0]);
        pixel[5] = float(by);
    }
    if (fogged)
    {
        u.right[3] = 1.0f;
        std::copy_n(fogged->fog, 4, u.fog);
        for (int i = 0; i < 3; ++i)
            fogColour[i] = float(fogged->fogColor[i]) / 255.0f;
    }
    SDL_GPUColorTargetInfo into{};
    into.texture = color;
    into.load_op = SDL_GPU_LOADOP_LOAD;
    into.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *const pass = SDL_BeginGPURenderPass(commands, &into, 1u, nullptr);
    if (!pass)
        return;
    const SDL_GPUViewport viewport{0.0f, 0.0f, targetW * float(scale), targetH * float(scale), 0.0f, 1.0f};
    SDL_SetGPUViewport(pass, &viewport);
    SDL_BindGPUGraphicsPipeline(pass, m_lifePipeline);
    const SDL_GPUBufferBinding buffer{m_lifeFlyers, 0u};
    SDL_BindGPUVertexBuffers(pass, 0u, &buffer, 1u);
    const SDL_GPUTextureSamplerBinding read{depth, m_lifeSampler};
    SDL_BindGPUFragmentSamplers(pass, 0u, &read, 1u);
    SDL_PushGPUVertexUniformData(commands, 0u, &u, sizeof(u));
    SDL_PushGPUFragmentUniformData(commands, 0u, pixel, sizeof(pixel));
    SDL_DrawGPUPrimitives(pass, 24u, uint32_t(all.size()), 0u, 0u);
    SDL_EndGPURenderPass(pass);
}

void Renderer::releaseLife(SDL_GPUDevice *device)
{
    if (m_lifePipeline)
        SDL_ReleaseGPUGraphicsPipeline(device, std::exchange(m_lifePipeline, nullptr));
    if (m_lifeFlyers)
        SDL_ReleaseGPUBuffer(device, std::exchange(m_lifeFlyers, nullptr));
    if (m_lifeTransfer)
        SDL_ReleaseGPUTransferBuffer(device, std::exchange(m_lifeTransfer, nullptr));
    if (m_lifeSampler)
        SDL_ReleaseGPUSampler(device, std::exchange(m_lifeSampler, nullptr));
    m_lifeFailed = m_lifeKnown = false;
}

} // namespace dq8::gfx::native
