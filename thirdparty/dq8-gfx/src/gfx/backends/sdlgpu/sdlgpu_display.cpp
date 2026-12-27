#include "gfx/prepared.h"
#include "gfx/backends/sdlgpu/sdlgpu_device.h"
#include "gfx/backends/sdlgpu/sdlgpu_window.h"

#include "gs_display.frag.spv.h"
#include "gs_reinterpret.vert.spv.h"
#include "present_fsr.frag.spv.h"
#include "present_sides.frag.spv.h"
#include "scene_ao.frag.spv.h"
#include "scene_light.frag.spv.h"
#include "scene_depth.frag.spv.h"
#include "scene_finish.frag.spv.h"
#include "scene_blur.frag.spv.h"
#ifdef DQ8_GFX_HAS_MSL
#include "gs_display.frag.msl.h"
#include "gs_reinterpret.vert.msl.h"
#endif

#include <algorithm>
#include <cmath>

namespace dq8::gfx {

double sdlGpuWideAspect(uint32_t windowWidth, uint32_t windowHeight) {
    const double window = double(std::max(windowWidth, 1u)) / double(std::max(windowHeight, 1u));
    return std::clamp(window, 4.0 / 3.0, 32.0 / 9.0);
}

double sdlGpuDisplayAspect(const SdlGpuDisplayOptions &options, uint32_t sourceWidth,
                           uint32_t sourceHeight, uint32_t windowWidth, uint32_t windowHeight,
                           int gameWidescreen) {
    switch (options.aspect) {
    case SdlGpuAspect::Auto:
        return gameWidescreen == 1 ? sdlGpuWideAspect(windowWidth, windowHeight) : 4.0 / 3.0;
    case SdlGpuAspect::Standard:
        return 4.0 / 3.0;
    case SdlGpuAspect::Wide:
        // 2: the game draws this screen for 4:3 (Rogue Galaxy: its full-screen menus).
        return gameWidescreen == 2 ? 4.0 / 3.0 : 16.0 / 9.0;
    case SdlGpuAspect::Native:
        return double(std::max(sourceWidth, 1u)) / double(std::max(sourceHeight, 1u));
    case SdlGpuAspect::Stretch:
        break;
    }
    return double(std::max(windowWidth, 1u)) / double(std::max(windowHeight, 1u));
}

SdlGpuRect sdlGpuDisplayRect(const SdlGpuDisplayOptions &options, uint32_t sourceWidth,
                             uint32_t sourceHeight, uint32_t windowWidth, uint32_t windowHeight,
                             int gameWidescreen) {
    if (sourceWidth == 0u || sourceHeight == 0u || windowWidth == 0u || windowHeight == 0u)
        return {};
    const double aspect = sdlGpuDisplayAspect(options, sourceWidth, sourceHeight, windowWidth,
                                              windowHeight, gameWidescreen);
    double width = windowWidth;
    double height = width / aspect;
    if (height > windowHeight) {
        height = windowHeight;
        width = height * aspect;
    }
    if (options.integerScale && options.aspect != SdlGpuAspect::Stretch) {
        // The largest whole multiple of the source height whose width at this
        // aspect still fits; square pixels then come out exact on both axes.
        for (uint32_t factor = static_cast<uint32_t>(windowHeight / sourceHeight); factor >= 1u; --factor) {
            const double scaledHeight = double(sourceHeight) * factor;
            const double scaledWidth = options.aspect == SdlGpuAspect::Native
                                           ? double(sourceWidth) * factor
                                           : scaledHeight * aspect;
            if (scaledWidth <= windowWidth + 0.5) {
                width = scaledWidth;
                height = scaledHeight;
                break;
            }
        }
    }
    SdlGpuRect rect;
    rect.width = std::clamp<uint32_t>(static_cast<uint32_t>(std::lround(width)), 1u, windowWidth);
    rect.height = std::clamp<uint32_t>(static_cast<uint32_t>(std::lround(height)), 1u, windowHeight);
    rect.x = (windowWidth - rect.width) / 2u;
    rect.y = (windowHeight - rect.height) / 2u;
    return rect;
}

bool SdlGpuDevice::composeDisplay(SDL_GPUTexture *circuit1, SDL_GPUTexture *circuit2,
                                  SDL_GPUTexture *destination, uint32_t width, uint32_t height,
                                  const GsDisplayUniforms &uniforms, SDL_GPUFence *&completed, std::string &error) {
    if (!m_displayPipeline) {
        SDL_GPUShaderCreateInfo vertexInfo{};
        vertexInfo.code = reinterpret_cast<const uint8_t *>(kGsReinterpretVertSpirv);
        vertexInfo.code_size = sizeof(kGsReinterpretVertSpirv);
        vertexInfo.entrypoint = "main";
        vertexInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
        vertexInfo.stage = SDL_GPU_SHADERSTAGE_VERTEX;
        SDL_GPUShaderCreateInfo fragmentInfo{};
        fragmentInfo.code = reinterpret_cast<const uint8_t *>(kGsDisplayFragSpirv);
        fragmentInfo.code_size = sizeof(kGsDisplayFragSpirv);
        fragmentInfo.entrypoint = "main";
        fragmentInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
        fragmentInfo.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        fragmentInfo.num_samplers = 2u;
        fragmentInfo.num_uniform_buffers = 1u;
#ifdef DQ8_GFX_HAS_MSL
        if ((SDL_GetGPUShaderFormats(m_device) & SDL_GPU_SHADERFORMAT_MSL) != 0) {
            vertexInfo.code = reinterpret_cast<const uint8_t *>(kGsReinterpretVertSpirvMsl);
            vertexInfo.code_size = sizeof(kGsReinterpretVertSpirvMsl);
            vertexInfo.entrypoint = "main0";
            vertexInfo.format = SDL_GPU_SHADERFORMAT_MSL;
            fragmentInfo.code = reinterpret_cast<const uint8_t *>(kGsDisplayFragSpirvMsl);
            fragmentInfo.code_size = sizeof(kGsDisplayFragSpirvMsl);
            fragmentInfo.entrypoint = "main0";
            fragmentInfo.format = SDL_GPU_SHADERFORMAT_MSL;
        }
#endif
        SDL_GPUShader *vertex = prepared::shader(m_device, &vertexInfo);
        if (!vertex) {
            error = std::string("SDL_CreateGPUShader(display vertex): ") + SDL_GetError();
            return false;
        }
        SDL_GPUShader *fragment = prepared::shader(m_device, &fragmentInfo);
        if (!fragment) {
            error = std::string("SDL_CreateGPUShader(display fragment): ") + SDL_GetError();
            SDL_ReleaseGPUShader(m_device, vertex);
            return false;
        }
        SDL_GPUColorTargetDescription colorTarget{};
        colorTarget.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vertex;
        info.fragment_shader = fragment;
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        info.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
        info.target_info.color_target_descriptions = &colorTarget;
        info.target_info.num_color_targets = 1u;
        m_displayPipeline = prepared::pipeline(m_device, &info, "display");
        SDL_ReleaseGPUShader(m_device, fragment);
        SDL_ReleaseGPUShader(m_device, vertex);
        if (!m_displayPipeline) {
            error = std::string("SDL_CreateGPUGraphicsPipeline(display): ") + SDL_GetError();
            return false;
        }
    }

    SDL_GPUCommandBuffer *commands = SDL_AcquireGPUCommandBuffer(m_device);
    if (!commands) {
        error = std::string("SDL_AcquireGPUCommandBuffer(display): ") + SDL_GetError();
        return false;
    }
    SDL_GPUColorTargetInfo target{};
    target.texture = destination;
    target.load_op = SDL_GPU_LOADOP_DONT_CARE;
    target.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &target, 1u, nullptr);
    if (!pass) {
        error = std::string("SDL_BeginGPURenderPass(display): ") + SDL_GetError();
        SDL_CancelGPUCommandBuffer(commands);
        return false;
    }
    SDL_BindGPUGraphicsPipeline(pass, m_displayPipeline);
    const SDL_GPUViewport viewport{0.0f, 0.0f, float(width), float(height), 0.0f, 1.0f};
    SDL_SetGPUViewport(pass, &viewport);
    const SDL_GPUTextureSamplerBinding bindings[] = {{circuit1, m_sampler}, {circuit2, m_sampler}};
    SDL_BindGPUFragmentSamplers(pass, 0u, bindings, 2u);
    SDL_PushGPUFragmentUniformData(commands, 0u, &uniforms, sizeof(uniforms));
    SDL_DrawGPUPrimitives(pass, 3u, 1u, 0u, 0u);
    SDL_EndGPURenderPass(pass);
    completed = SDL_SubmitGPUCommandBufferAndAcquireFence(commands);
    if (!completed) {
        error = std::string("SDL_SubmitGPUCommandBufferAndAcquireFence(display): ") + SDL_GetError();
        return false;
    }
    return true;
}

bool SdlGpuDevice::drawSides(SDL_GPUCommandBuffer *commands, SDL_GPUTexture *target, SDL_GPUTextureFormat format,
                             uint32_t width, uint32_t height, SDL_GPUTexture *source, uint32_t sourceWidth,
                             uint32_t sourceHeight, bool blur, float brightness, std::string &error) {
    // SPIR-V only: elsewhere the bars stay black.
    if ((SDL_GetGPUShaderFormats(m_device) & SDL_GPU_SHADERFORMAT_SPIRV) == 0) {
        error = "no SPIR-V shaders on this device";
        return false;
    }
    if (!m_linearSampler) {
        SDL_GPUSamplerCreateInfo samplerInfo{};
        samplerInfo.min_filter = SDL_GPU_FILTER_LINEAR;
        samplerInfo.mag_filter = SDL_GPU_FILTER_LINEAR;
        samplerInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        samplerInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        samplerInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        samplerInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        m_linearSampler = SDL_CreateGPUSampler(m_device, &samplerInfo);
        if (!m_linearSampler) {
            error = std::string("SDL_CreateGPUSampler(sides): ") + SDL_GetError();
            return false;
        }
    }
    if (m_sidesPipeline && m_sidesFormat != format) {
        SDL_ReleaseGPUGraphicsPipeline(m_device, m_sidesPipeline);
        m_sidesPipeline = nullptr;
    }
    if (!m_sidesPipeline) {
        SDL_GPUShaderCreateInfo vertexInfo{};
        vertexInfo.code = reinterpret_cast<const uint8_t *>(kGsReinterpretVertSpirv);
        vertexInfo.code_size = sizeof(kGsReinterpretVertSpirv);
        vertexInfo.entrypoint = "main";
        vertexInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
        vertexInfo.stage = SDL_GPU_SHADERSTAGE_VERTEX;
        SDL_GPUShaderCreateInfo fragmentInfo{};
        fragmentInfo.code = reinterpret_cast<const uint8_t *>(kPresentSidesFragSpirv);
        fragmentInfo.code_size = sizeof(kPresentSidesFragSpirv);
        fragmentInfo.entrypoint = "main";
        fragmentInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
        fragmentInfo.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        fragmentInfo.num_samplers = 1u;
        fragmentInfo.num_uniform_buffers = 1u;
        SDL_GPUShader *vertex = prepared::shader(m_device, &vertexInfo);
        if (!vertex) {
            error = std::string("SDL_CreateGPUShader(sides vertex): ") + SDL_GetError();
            return false;
        }
        SDL_GPUShader *fragment = prepared::shader(m_device, &fragmentInfo);
        if (!fragment) {
            error = std::string("SDL_CreateGPUShader(sides fragment): ") + SDL_GetError();
            SDL_ReleaseGPUShader(m_device, vertex);
            return false;
        }
        SDL_GPUColorTargetDescription colorTarget{};
        colorTarget.format = format;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vertex;
        info.fragment_shader = fragment;
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        info.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
        info.target_info.color_target_descriptions = &colorTarget;
        info.target_info.num_color_targets = 1u;
        m_sidesPipeline = prepared::pipeline(m_device, &info, "sides");
        SDL_ReleaseGPUShader(m_device, fragment);
        SDL_ReleaseGPUShader(m_device, vertex);
        if (!m_sidesPipeline) {
            error = std::string("SDL_CreateGPUGraphicsPipeline(sides): ") + SDL_GetError();
            return false;
        }
        m_sidesFormat = format;
    }

    SDL_GPUColorTargetInfo targetInfo{};
    targetInfo.texture = target;
    targetInfo.load_op = SDL_GPU_LOADOP_DONT_CARE;
    targetInfo.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &targetInfo, 1u, nullptr);
    if (!pass) {
        error = std::string("SDL_BeginGPURenderPass(sides): ") + SDL_GetError();
        return false;
    }
    SDL_BindGPUGraphicsPipeline(pass, m_sidesPipeline);
    const SDL_GPUViewport viewport{0.0f, 0.0f, float(width), float(height), 0.0f, 1.0f};
    SDL_SetGPUViewport(pass, &viewport);
    const SDL_GPUTextureSamplerBinding binding{source, m_linearSampler};
    SDL_BindGPUFragmentSamplers(pass, 0u, &binding, 1u);
    const float uniforms[8] = {float(width), float(height), brightness, blur ? 1.0f : 0.0f,
                               float(sourceWidth), float(sourceHeight), 0.0f, 0.0f};
    SDL_PushGPUFragmentUniformData(commands, 0u, uniforms, sizeof(uniforms));
    SDL_DrawGPUPrimitives(pass, 3u, 1u, 0u, 0u);
    SDL_EndGPURenderPass(pass);
    return true;
}

bool SdlGpuDevice::drawFsr(SDL_GPUCommandBuffer *commands, SDL_GPUTexture *target, SDL_GPUTextureFormat format,
                           const uint32_t to[4], SDL_GPULoadOp loadOp, SDL_GPUTexture *source,
                           const uint32_t region[4], bool rcas, float sharpness, std::string &error) {
    if ((SDL_GetGPUShaderFormats(m_device) & SDL_GPU_SHADERFORMAT_SPIRV) == 0) {
        error = "no SPIR-V shaders on this device";
        return false;
    }
    // A pipeline per target format: the scratch's RGBA8 and the window's.
    size_t slot = 0u;
    while (slot < 2u && m_fsrPipelines[slot] && m_fsrFormats[slot] != format)
        ++slot;
    if (slot == 2u) {
        SDL_ReleaseGPUGraphicsPipeline(m_device, m_fsrPipelines[1]);
        m_fsrPipelines[1] = nullptr;
        slot = 1u;
    }
    if (!m_fsrPipelines[slot]) {
        SDL_GPUShaderCreateInfo vertexInfo{};
        vertexInfo.code = reinterpret_cast<const uint8_t *>(kGsReinterpretVertSpirv);
        vertexInfo.code_size = sizeof(kGsReinterpretVertSpirv);
        vertexInfo.entrypoint = "main";
        vertexInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
        vertexInfo.stage = SDL_GPU_SHADERSTAGE_VERTEX;
        SDL_GPUShaderCreateInfo fragmentInfo{};
        fragmentInfo.code = reinterpret_cast<const uint8_t *>(kPresentFsrFragSpirv);
        fragmentInfo.code_size = sizeof(kPresentFsrFragSpirv);
        fragmentInfo.entrypoint = "main";
        fragmentInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
        fragmentInfo.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        fragmentInfo.num_samplers = 1u;
        fragmentInfo.num_uniform_buffers = 1u;
        SDL_GPUShader *vertex = prepared::shader(m_device, &vertexInfo);
        if (!vertex) {
            error = std::string("SDL_CreateGPUShader(fsr vertex): ") + SDL_GetError();
            return false;
        }
        SDL_GPUShader *fragment = prepared::shader(m_device, &fragmentInfo);
        if (!fragment) {
            error = std::string("SDL_CreateGPUShader(fsr fragment): ") + SDL_GetError();
            SDL_ReleaseGPUShader(m_device, vertex);
            return false;
        }
        SDL_GPUColorTargetDescription colorTarget{};
        colorTarget.format = format;
        SDL_GPUGraphicsPipelineCreateInfo info{};
        info.vertex_shader = vertex;
        info.fragment_shader = fragment;
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        info.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
        info.target_info.color_target_descriptions = &colorTarget;
        info.target_info.num_color_targets = 1u;
        m_fsrPipelines[slot] = prepared::pipeline(m_device, &info, "fsr");
        SDL_ReleaseGPUShader(m_device, fragment);
        SDL_ReleaseGPUShader(m_device, vertex);
        if (!m_fsrPipelines[slot]) {
            error = std::string("SDL_CreateGPUGraphicsPipeline(fsr): ") + SDL_GetError();
            return false;
        }
        m_fsrFormats[slot] = format;
    }
    if (!m_linearSampler) {
        SDL_GPUSamplerCreateInfo samplerInfo{};
        samplerInfo.min_filter = SDL_GPU_FILTER_LINEAR;
        samplerInfo.mag_filter = SDL_GPU_FILTER_LINEAR;
        samplerInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        samplerInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        samplerInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        samplerInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        m_linearSampler = SDL_CreateGPUSampler(m_device, &samplerInfo);
        if (!m_linearSampler) {
            error = std::string("SDL_CreateGPUSampler(fsr): ") + SDL_GetError();
            return false;
        }
    }
    SDL_GPUColorTargetInfo targetInfo{};
    targetInfo.texture = target;
    targetInfo.load_op = loadOp;
    targetInfo.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &targetInfo, 1u, nullptr);
    if (!pass) {
        error = std::string("SDL_BeginGPURenderPass(fsr): ") + SDL_GetError();
        return false;
    }
    SDL_BindGPUGraphicsPipeline(pass, m_fsrPipelines[slot]);
    const SDL_GPUViewport viewport{float(to[0]), float(to[1]), float(to[2]), float(to[3]), 0.0f, 1.0f};
    SDL_SetGPUViewport(pass, &viewport);
    const SDL_Rect scissor{int(to[0]), int(to[1]), int(to[2]), int(to[3])};
    SDL_SetGPUScissor(pass, &scissor);
    const SDL_GPUTextureSamplerBinding binding{source, m_linearSampler};
    SDL_BindGPUFragmentSamplers(pass, 0u, &binding, 1u);
    const float uniforms[12] = {float(to[0]),     float(to[1]),     float(to[2]),     float(to[3]),
                                float(region[0]), float(region[1]), float(region[2]), float(region[3]),
                                rcas ? 1.0f : 0.0f, sharpness, 0.0f, 0.0f};
    SDL_PushGPUFragmentUniformData(commands, 0u, uniforms, sizeof(uniforms));
    SDL_DrawGPUPrimitives(pass, 3u, 1u, 0u, 0u);
    SDL_EndGPURenderPass(pass);
    return true;
}

SDL_GPUGraphicsPipeline *SdlGpuDevice::createScenePipeline(ScenePass kind, std::string &error, bool ahead) {
    const bool light = kind == ScenePass::Light, depthOnly = kind == ScenePass::Depth;
    const bool blur = kind == ScenePass::Blur; // Motion Blur: into the picture, as the finish
    const bool occlusion = kind == ScenePass::Occlusion || light || depthOnly;
    SDL_GPUShaderCreateInfo vertexInfo{};
    vertexInfo.code = reinterpret_cast<const uint8_t *>(kGsReinterpretVertSpirv);
    vertexInfo.code_size = sizeof(kGsReinterpretVertSpirv);
    vertexInfo.entrypoint = "main";
    vertexInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
    vertexInfo.stage = SDL_GPU_SHADERSTAGE_VERTEX;
    SDL_GPUShaderCreateInfo fragmentInfo{};
    fragmentInfo.code = reinterpret_cast<const uint8_t *>(depthOnly ? kSceneDepthFragSpirv : blur ? kSceneBlurFragSpirv : light ? kSceneLightFragSpirv : occlusion ? kSceneAoFragSpirv : kSceneFinishFragSpirv);
    fragmentInfo.code_size = depthOnly ? sizeof(kSceneDepthFragSpirv) : blur ? sizeof(kSceneBlurFragSpirv) : light ? sizeof(kSceneLightFragSpirv) : occlusion ? sizeof(kSceneAoFragSpirv) : sizeof(kSceneFinishFragSpirv);
    fragmentInfo.entrypoint = "main";
    fragmentInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
    fragmentInfo.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    // With the surface pass's picture (native_meshes.cpp drawSurface) before the sun's map.
    fragmentInfo.num_samplers = depthOnly ? 1u : blur ? 3u : light ? 5u : occlusion ? 2u : 11u;
    fragmentInfo.num_uniform_buffers = 1u;
    SDL_GPUShader *vertex = prepared::shader(m_device, &vertexInfo);
    SDL_GPUShader *fragment = vertex ? prepared::shader(m_device, &fragmentInfo) : nullptr;
    if (!fragment) {
        error = std::string("SDL_CreateGPUShader(scene): ") + SDL_GetError();
        if (vertex)
            SDL_ReleaseGPUShader(m_device, vertex);
        return nullptr;
    }
    SDL_GPUColorTargetDescription colorTarget{};
    colorTarget.format = depthOnly ? SDL_GPU_TEXTUREFORMAT_R32_FLOAT : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    if (!occlusion) {
        SDL_GPUColorTargetBlendState &blend = colorTarget.blend_state;
        blend.enable_color_write_mask = true;
        blend.color_write_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
        blend.enable_blend = kind == ScenePass::Multiply;
        blend.src_color_blendfactor = SDL_GPU_BLENDFACTOR_DST_COLOR;
        blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        blend.color_blend_op = SDL_GPU_BLENDOP_ADD;
        blend.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    }
    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex;
    info.fragment_shader = fragment;
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    info.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_1;
    info.target_info.color_target_descriptions = &colorTarget;
    info.target_info.num_color_targets = 1u;
    SDL_GPUGraphicsPipeline *pipeline = prepared::pipeline(m_device, &info, "scene", uint32_t(kind), ahead);
    SDL_ReleaseGPUShader(m_device, fragment);
    SDL_ReleaseGPUShader(m_device, vertex);
    if (!pipeline) {
        error = std::string("SDL_CreateGPUGraphicsPipeline(scene): ") + SDL_GetError();
        return nullptr;
    }
    return pipeline;
}

bool SdlGpuDevice::drawScenePass(SDL_GPUCommandBuffer *commands, ScenePass kind, SDL_GPUTexture *target,
                                 uint32_t width, uint32_t height, const SDL_Rect &scissor,
                                 SDL_GPUTexture *const *sources, uint32_t sourceCount, std::span<const float> uniforms,
                                 std::string &error) {
    const bool light = kind == ScenePass::Light, depthOnly = kind == ScenePass::Depth;
    const bool blur = kind == ScenePass::Blur; // Motion Blur: into the picture, as the finish
    const bool occlusion = kind == ScenePass::Occlusion || light || depthOnly;
    SDL_GPUGraphicsPipeline *pipeline = m_scenePipelines.get(
        int(kind), [&](const int &, bool ahead) { return createScenePipeline(kind, error, ahead); });
    if (!pipeline)
        return false;
    if (!m_linearSampler) {
        SDL_GPUSamplerCreateInfo samplerInfo{};
        samplerInfo.min_filter = SDL_GPU_FILTER_LINEAR;
        samplerInfo.mag_filter = SDL_GPU_FILTER_LINEAR;
        samplerInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        samplerInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        samplerInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        samplerInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        m_linearSampler = SDL_CreateGPUSampler(m_device, &samplerInfo);
        if (!m_linearSampler) {
            error = std::string("SDL_CreateGPUSampler(scene): ") + SDL_GetError();
            return false;
        }
    }
    // The sun's map comes last, read by comparing. Without one, a texel of depth stands in.
    const bool sun = light || (!occlusion && !blur);
    if (sun && !m_sunSampler) {
        SDL_GPUSamplerCreateInfo samplerInfo{};
        samplerInfo.min_filter = samplerInfo.mag_filter = SDL_GPU_FILTER_LINEAR;
        samplerInfo.address_mode_u = samplerInfo.address_mode_v = samplerInfo.address_mode_w =
            SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
        samplerInfo.enable_compare = true;
        samplerInfo.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
        m_sunSampler = SDL_CreateGPUSampler(m_device, &samplerInfo);
        SDL_GPUTextureCreateInfo none{};
        none.type = SDL_GPU_TEXTURETYPE_2D;
        none.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        none.format = SDL_GPUTextureSupportsFormat(m_device, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, none.type, none.usage)
                          ? SDL_GPU_TEXTUREFORMAT_D32_FLOAT
                          : SDL_GPU_TEXTUREFORMAT_D24_UNORM;
        none.width = none.height = none.layer_count_or_depth = none.num_levels = 1u;
        m_noSun = SDL_CreateGPUTexture(m_device, &none);
        if (!m_sunSampler || !m_noSun) {
            error = std::string("sun map sampler: ") + SDL_GetError();
            return false;
        }
    }
    SDL_GPUColorTargetInfo targetInfo{};
    targetInfo.texture = target;
    targetInfo.load_op = occlusion ? SDL_GPU_LOADOP_DONT_CARE : SDL_GPU_LOADOP_LOAD;
    targetInfo.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *pass = SDL_BeginGPURenderPass(commands, &targetInfo, 1u, nullptr);
    if (!pass) {
        error = std::string("SDL_BeginGPURenderPass(scene): ") + SDL_GetError();
        return false;
    }
    SDL_BindGPUGraphicsPipeline(pass, pipeline);
    const SDL_GPUViewport viewport{0.0f, 0.0f, float(width), float(height), 0.0f, 1.0f};
    SDL_SetGPUViewport(pass, &viewport);
    SDL_SetGPUScissor(pass, &scissor);
    SDL_GPUTextureSamplerBinding bindings[11] = {};
    if (sourceCount > 11u) {
        error = "scene pass: too many sources";
        SDL_EndGPURenderPass(pass);
        return false;
    }
    for (uint32_t index = 0u; index < sourceCount; ++index)
        bindings[index] = {sources[index], ((!occlusion || light) && index == 0u) || (!occlusion && index == 7u) ? m_linearSampler : m_sampler};
    if (sun)
        bindings[sourceCount - 1u] = {sources[sourceCount - 1u] ? sources[sourceCount - 1u] : m_noSun, m_sunSampler};
    SDL_BindGPUFragmentSamplers(pass, 0u, bindings, sourceCount);
    SDL_PushGPUFragmentUniformData(commands, 0u, uniforms.data(), static_cast<uint32_t>(uniforms.size_bytes()));
    SDL_DrawGPUPrimitives(pass, 3u, 1u, 0u, 0u);
    SDL_EndGPURenderPass(pass);
    return true;
}

} // namespace dq8::gfx
