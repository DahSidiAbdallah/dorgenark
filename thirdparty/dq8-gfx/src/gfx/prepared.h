#pragma once
// Drawing setups (shaders and pipelines), made through here so that a slow one can be seen and
// tested. A driver that has not met one before compiles it when it is made: seconds, on some.

#include <SDL3/SDL_gpu.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

namespace dq8::gfx::prepared
{
// DQ8_GFX_COLD_SHADERS=N (tests only): the driver takes every shader for one it has never met, as on
// a first start: N goes in the SPIR-V header's generator word, which changes nothing it draws.
inline SDL_GPUShader *shader(SDL_GPUDevice *device, const SDL_GPUShaderCreateInfo *info)
{
    static const uint32_t cold = [] {
        const char *value = std::getenv("DQ8_GFX_COLD_SHADERS");
        return value ? static_cast<uint32_t>(std::strtoul(value, nullptr, 10)) : 0u;
    }();
    if (cold == 0u || info->format != SDL_GPU_SHADERFORMAT_SPIRV || info->code_size < 20u)
        return SDL_CreateGPUShader(device, info);
    std::vector<uint32_t> code(info->code_size / 4u);
    std::memcpy(code.data(), info->code, code.size() * 4u);
    code[2] = cold;
    SDL_GPUShaderCreateInfo changed = *info;
    changed.code = reinterpret_cast<const uint8_t *>(code.data());
    return SDL_CreateGPUShader(device, &changed);
}

// Says so in the log when it took long enough to be felt. `ahead`: made before anything waits for it.
inline SDL_GPUGraphicsPipeline *pipeline(SDL_GPUDevice *device, const SDL_GPUGraphicsPipelineCreateInfo *info,
                                         const char *what, uint32_t key = 0u, bool ahead = false)
{
    const auto from = std::chrono::steady_clock::now();
    SDL_GPUGraphicsPipeline *made = SDL_CreateGPUGraphicsPipeline(device, info);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
    if (ms > 50.0)
        std::fprintf(stderr, "[gfx] setup %s %x prepared in %.0f ms%s\n", what, key, ms, ahead ? ", ahead" : " while drawing");
    return made;
}
// How many threads prepare ahead: a few of the processor's, never most of them.
inline unsigned aheadThreads()
{
    const unsigned all = std::thread::hardware_concurrency();
    return all >= 12u ? 3u : all >= 8u ? 2u : 1u;
}
} // namespace dq8::gfx::prepared
