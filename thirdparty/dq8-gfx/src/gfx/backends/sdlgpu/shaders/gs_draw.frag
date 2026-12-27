#version 450

// GS pixel pipeline: texture lookup, TFX combine, fog, alpha test.
//
// Apple GPUs use framebuffer fetch for GS integer blending and destination
// tests. Other devices use the fixed-function mapping in sdlgpu_device.cpp,
// and for the draws it cannot express (a destination alpha test, a blend
// weighted by destination alpha) the DQ8_DESTINATION_COPY variant, which
// reads the destination from a snapshot of the target taken before the draw
// (Rogue Galaxy: added).
//
// Filtering and wrapping are done by hand rather than by the sampler because
// GS wrap modes REGION_CLAMP and REGION_REPEAT have no sampler equivalent:
// REGION_REPEAT is a bitwise and/or on the texel index.
//
// SDL3 GPU's SPIR-V binding convention: fragment textures live in set 2 and
// fragment uniform buffers in set 3.

layout(location = 0) noperspective in vec2 vTexCoord;
layout(location = 1) noperspective in float vQ;
layout(location = 2) noperspective in vec4 vColor;
layout(location = 3) noperspective in float vFog;

layout(set = 2, binding = 0) uniform sampler2D gsTexture;
#ifdef DQ8_FRAMEBUFFER_FETCH
layout(input_attachment_index = 0, set = 2, binding = 1) uniform subpassInput gsDestination;
#elif defined(DQ8_DESTINATION_COPY)
layout(set = 2, binding = 1) uniform sampler2D gsDestinationCopy;
#endif

layout(set = 3, binding = 0) uniform FragmentParams {
    // x: feature bits (FLAG_*)
    // y: alpha-test comparison (GsAlphaTest)
    // z: texture function (GsTextureFunction)
    // w: wrap modes, U in bits 0-1 and V in bits 2-3
    uvec4 control;
    // xyz: FOGCOL. w: fixed alpha reference for the alpha test, 0..1.
    vec4 fog;
    // xy: texture size in texels. zw: its reciprocal.
    vec4 textureSize;
    // REGION_* bounds in texels: minU, maxU, minV, maxV.
    vec4 region;
    // x: factor applied to the emitted alpha so fixed-function blending sees
    //    the GS's /128 scale. 1.0 when the alpha channel must stay exact.
    // y: physical texels per GS texel. Above 1 when the bound texture is a
    //    render target being sampled directly, which is stored at the render
    //    scale rather than the GS's own resolution.
    // zw: live-target format (1=CT24, 2=CT16) and TA0 | TA1<<8 | AEM<<16.
    vec4 misc;
    // ALPHA operands/FIX, FBMSK, TEST, ABE/COLCLAMP/PABE/FBA and framebuffer PSM.
    uvec4 blend;
} params;

layout(location = 0) out vec4 outColor;
#ifdef DQ8_DUAL_SOURCE
// The source-alpha blend's factor, A/128, for SDL_GPU_BLENDFACTOR_SRC1_ALPHA;
// outColor keeps the exact alpha the GS stores (Rogue Galaxy: added).
layout(location = 0, index = 1) out vec4 outFactor;
#endif

const uint FLAG_TME = 1u << 0u;
const uint FLAG_FST = 1u << 1u;
const uint FLAG_TCC = 1u << 2u;
const uint FLAG_FGE = 1u << 3u;
const uint FLAG_ATE = 1u << 4u;
const uint FLAG_LINEAR = 1u << 5u;
const uint FLAG_NATIVE_GRID = 1u << 6u;
// A blend factor past one, split in two draws (kFragFlagUpToOne/PastOne).
const uint FLAG_UP_TO_ONE = 1u << 7u;
// An icon drawn into the minimap's picture (sdlgpu_device.h): stores alpha 255.
const uint FLAG_MAP_ICON = 1u << 14u;
const uint FLAG_PAST_ONE = 1u << 8u;
// The modulated alpha rounded as before, for comparisons (DQ8_GFX_ROUNDED_ALPHA).
const uint FLAG_ROUNDED_ALPHA = 1u << 9u;
const uint FLAG_ANISO = 1u << 10u;
const uint FLAG_MAP_RELIEF = 1u << 11u;
const uint FLAG_MAP_PANEL = 1u << 12u;
const uint FLAG_WHOLE_STEPS = 1u << 13u;

const uint WRAP_REPEAT = 0u;
const uint WRAP_CLAMP = 1u;
const uint WRAP_REGION_CLAMP = 2u;
const uint WRAP_REGION_REPEAT = 3u;

const uint TFX_MODULATE = 0u;
const uint TFX_DECAL = 1u;
const uint TFX_HIGHLIGHT = 2u;
const uint TFX_HIGHLIGHT2 = 3u;

const uint ATST_NEVER = 0u;
const uint ATST_ALWAYS = 1u;
const uint ATST_LESS = 2u;
const uint ATST_LEQUAL = 3u;
const uint ATST_EQUAL = 4u;
const uint ATST_GEQUAL = 5u;
const uint ATST_GREATER = 6u;
const uint ATST_NOTEQUAL = 7u;

int wrapAxis(int texel, uint mode, int size, int regionMin, int regionMax) {
    if (mode == WRAP_CLAMP)
        return clamp(texel, 0, size - 1);
    if (mode == WRAP_REGION_CLAMP)
        return clamp(texel, regionMin, regionMax);
    if (mode == WRAP_REGION_REPEAT)
        // MINU is a mask and MAXU the bits or-ed back in, not a range.
        return (texel & regionMin) | regionMax;
    // REPEAT wraps to the power-of-two texture size.
    return texel & (size - 1);
}

// Where inside its GS texel a tap lands once a clamp moved it: at the edge's
// outermost physical texel. Keeping the tap's place inside the clamped GS
// texel read one well inside it: at 4x a bilinear tap one physical texel left
// of a glyph's host version read three texels in, the glyph's own stroke,
// and drew it again as a light line left of its border (Rogue Galaxy: added).
float clampedSubTexel(uint mode, int texel, int wrapped, float subTexel) {
    if (mode != WRAP_CLAMP && mode != WRAP_REGION_CLAMP)
        return subTexel;
    return texel < wrapped ? 0.0 : texel > wrapped ? 0.999 : subTexel;
}

// Wrapping is defined on GS texel indices, so it is applied in that space and
// the result scaled afterwards. `subTexel` selects a point inside the GS texel
// when the bound texture holds several physical texels per GS one, which is
// what keeps a render target's extra detail instead of averaging it away.
// For a native-grid draw from an upscaled source at the target's own scale:
// the sub-sample plane this fragment writes, so a bit-exact copy keeps each
// plane separate. Negative when unused.
vec2 g_plane = vec2(-1.0);

// A live target's texel as its view's format reads it: CT24 and CT16 take
// their alpha from TEXA (params.misc.z: 1 CT24, 2 CT16).
vec4 convertTexel(vec4 color) {
    const uint format = uint(params.misc.z);
    if (format != 0u) {
        uvec4 raw = uvec4(round(color * 255.0));
        const uint texa = uint(params.misc.w);
        const bool alphaBit = format == 2u && raw.a >= 128u;
        if (format == 2u)
            raw.rgb = (raw.rgb >> 3u) << 3u;
        const bool transparent = !alphaBit && (texa & 65536u) != 0u &&
                                 all(equal(raw.rgb, uvec3(0u)));
        raw.a = transparent ? 0u : alphaBit ? ((texa >> 8u) & 255u) : (texa & 255u);
        color = vec4(raw) / 255.0;
    }
    return color;
}

vec4 fetchTexelAt(ivec2 texel, vec2 subTexel) {
    const ivec2 size = ivec2(params.textureSize.xy);
    const uint wrapU = params.control.w & 3u;
    const uint wrapV = (params.control.w >> 2u) & 3u;
    const ivec4 region = ivec4(params.region);
    ivec2 wrapped = ivec2(wrapAxis(texel.x, wrapU, size.x, region.x, region.y),
                          wrapAxis(texel.y, wrapV, size.y, region.z, region.w));
    wrapped = clamp(wrapped, ivec2(0), size - 1);
    const vec2 sub = vec2(clampedSubTexel(wrapU, texel.x, wrapped.x, subTexel.x),
                          clampedSubTexel(wrapV, texel.y, wrapped.y, subTexel.y));

    const int scale = max(int(params.misc.y), 1);
    ivec2 physical = wrapped * scale;
    if (scale > 1)
        physical += g_plane.x >= 0.0 ? ivec2(g_plane)
                                     : ivec2(clamp(sub, vec2(0.0), vec2(0.999)) * float(scale));
    // Within the bound texture too: an upscaled target's sub-pixels past the
    // GS's last sample may reach a texel beyond the target, which the CPU
    // side does not pad when the GS itself never reads it.
    const ivec2 bound = min(size * scale, textureSize(gsTexture, 0)) - 1;
    return convertTexel(texelFetch(gsTexture, clamp(physical, ivec2(0), bound), 0));
}

vec4 fetchTexel(ivec2 texel) {
    // Centre of the GS texel: the right point for a corner of a bilinear tap.
    return fetchTexelAt(texel, vec2(0.5));
}

// The GS interpolates texture coordinates in fixed point, so a 1:1 copy lands
// exactly on each texel; the host interpolates in float and can land a hair
// below, where floor() picks the previous texel. DQ8 copies every frame to
// its display buffer in 16-pixel strips, and that pulled 4-pixel groups of
// dialog borders one row out of line. Far below the GS's 1/16 texel
// precision, so no coordinate the GS could produce rounds differently.
const float POINT_SAMPLE_BIAS = 1.0 / 256.0;

// Where this pixel samples the texture, in texels.
vec2 pixelTexel() {
    if ((params.control.x & FLAG_FST) != 0u) {
        // UV is already in texels, at 1/16 precision.
        return vTexCoord;
    }
    // STQ: the GS divides per pixel, which is why Q is interpolated
    // separately rather than folded into gl_Position.
    const float q = abs(vQ) > 1.0e-8 ? vQ : 1.0;
    return (vTexCoord / q) * params.textureSize.xy;
}

vec4 sampleTextureAt(vec2 texel) {

    if ((params.control.x & FLAG_NATIVE_GRID) != 0u) {
        // Move the coordinate to where the GS samples this native pixel:
        // GS pixel p covers host pixels [p*scale, (p+1)*scale) and is sampled
        // at the centre of the first. UVs are affine in a UV draw, so the
        // derivatives carry it exactly.
        // Integer arithmetic: a float divide by 3 lands just under a whole
        // number (600 / 3 -> 199.99998), so mod() returned 3 for plane 0 and
        // every copy at an odd scale read the next GS pixel there.
        const int scale = int((params.control.x >> 24u) & 15u);
        const ivec2 host = ivec2(gl_FragCoord.xy);
        const ivec2 plane = host % scale;
        const vec2 offset = -vec2(plane);
        texel += dFdx(texel) * offset.x + dFdy(texel) * offset.y;
        if (int(params.misc.y) == scale)
            g_plane = vec2(plane);
    }

    if ((params.control.x & FLAG_LINEAR) == 0u) {
        const vec2 base = floor(texel + POINT_SAMPLE_BIAS);
        return fetchTexelAt(ivec2(base), texel - base);
    }

    // An upscaled render target filtered across its own physical texels, as
    // a GS drawing at the higher resolution would: averaging native texels
    // instead brings every copy of the frame back down to native detail, and
    // DQ8 copies the whole frame to its display buffer bilinearly. Native-grid
    // copies keep their sub-sample plane and stay on the GS path below.
    const int sourceScale = max(int(params.misc.y), 1);
    if (sourceScale > 1 && g_plane.x < 0.0) {
        const vec2 physical = texel * float(sourceScale) - 0.5;
        const ivec2 first = ivec2(floor(physical));
        const vec2 weight = physical - vec2(first);
        // A target clamped in both axes, all four taps inside the clamp
        // (Rogue Galaxy: added): each tap's physical texel is itself,
        // as the general path below works out the long way, so the taps are
        // read directly. Textured draws were a few times an untextured one's
        // cost a pixel at 8x, most of it this arithmetic.
        const uint wrapU = params.control.w & 3u;
        const uint wrapV = (params.control.w >> 2u) & 3u;
        if ((wrapU == WRAP_CLAMP || wrapU == WRAP_REGION_CLAMP) &&
            (wrapV == WRAP_CLAMP || wrapV == WRAP_REGION_CLAMP)) {
            const ivec2 size = ivec2(params.textureSize.xy);
            const ivec4 region = ivec4(params.region);
            const ivec2 low = clamp(ivec2(wrapU == WRAP_CLAMP ? 0 : region.x, wrapV == WRAP_CLAMP ? 0 : region.z),
                                    ivec2(0), size - 1);
            const ivec2 high = clamp(ivec2(wrapU == WRAP_CLAMP ? size.x - 1 : region.y,
                                           wrapV == WRAP_CLAMP ? size.y - 1 : region.w),
                                     ivec2(0), size - 1);
            if (all(greaterThanEqual(first, low * sourceScale)) &&
                all(lessThan(first + 1, (high + 1) * sourceScale))) {
                const ivec2 bound = min(size * sourceScale, textureSize(gsTexture, 0)) - 1;
                const vec4 c00 = convertTexel(texelFetch(gsTexture, clamp(first, ivec2(0), bound), 0));
                const vec4 c10 = convertTexel(texelFetch(gsTexture, clamp(first + ivec2(1, 0), ivec2(0), bound), 0));
                const vec4 c01 = convertTexel(texelFetch(gsTexture, clamp(first + ivec2(0, 1), ivec2(0), bound), 0));
                const vec4 c11 = convertTexel(texelFetch(gsTexture, clamp(first + ivec2(1, 1), ivec2(0), bound), 0));
                return mix(mix(c00, c10, weight.x), mix(c01, c11, weight.x), weight.y);
            }
        }
        const float inverse = 1.0 / float(sourceScale);
        vec4 taps[4];
        for (int i = 0; i < 4; ++i) {
            const ivec2 p = first + ivec2(i & 1, i >> 1);
            // floor(p / scale), texels left of zero included, as the GS
            // wraps them. A float divide by 3 can land just below a whole
            // number; (p + 0.5) / scale is never within 0.5 / scale of one,
            // far past the float's error, so its floor is exact without the
            // integer divides, which were most of a textured draw's cost at
            // 8x (Rogue Galaxy: changed).
            const ivec2 gsTexel = ivec2(floor((vec2(p) + 0.5) * inverse));
            const vec2 sub = (vec2(p - gsTexel * sourceScale) + 0.5) / float(sourceScale);
            taps[i] = fetchTexelAt(gsTexel, sub);
        }
        return mix(mix(taps[0], taps[1], weight.x), mix(taps[2], taps[3], weight.x), weight.y);
    }

    // Bilinear about the texel centre, matching the GS's half-texel offset.
    vec2 base = texel - 0.5;
    // The GS weighs the four texels with 4 fractional bits. Copies through a
    // reinterpreted format depend on that: DQ8 moves a shadow mask into
    // alpha by copying CT16 halves with coordinates that drift by up to 1/16
    // texel, and a float weight of a few percent on the next row flips the
    // 1-bit alpha it carries. UV (2D) draws only; 3D keeps full precision.
    if ((params.control.x & FLAG_FST) != 0u)
        base = floor(base * 16.0 + 0.002) / 16.0;
    const vec2 fraction = fract(base);
    const ivec2 corner = ivec2(floor(base));
    // A texture at its own size (the cache's, not an upscaled target):
    // each axis wraps its two texels once, rather than each of the four
    // taps wrapping both (Rogue Galaxy: added); the same texels as
    // fetchTexel's.
    if (int(params.misc.y) <= 1) {
        const ivec2 size = ivec2(params.textureSize.xy);
        const ivec4 region = ivec4(params.region);
        const uint wrapU = params.control.w & 3u;
        const uint wrapV = (params.control.w >> 2u) & 3u;
        const ivec2 bound = min(size, textureSize(gsTexture, 0)) - 1;
        const int x0 = clamp(clamp(wrapAxis(corner.x, wrapU, size.x, region.x, region.y), 0, size.x - 1), 0, bound.x);
        const int x1 = clamp(clamp(wrapAxis(corner.x + 1, wrapU, size.x, region.x, region.y), 0, size.x - 1), 0, bound.x);
        const int y0 = clamp(clamp(wrapAxis(corner.y, wrapV, size.y, region.z, region.w), 0, size.y - 1), 0, bound.y);
        const int y1 = clamp(clamp(wrapAxis(corner.y + 1, wrapV, size.y, region.z, region.w), 0, size.y - 1), 0, bound.y);
        const vec4 d00 = convertTexel(texelFetch(gsTexture, ivec2(x0, y0), 0));
        const vec4 d10 = convertTexel(texelFetch(gsTexture, ivec2(x1, y0), 0));
        const vec4 d01 = convertTexel(texelFetch(gsTexture, ivec2(x0, y1), 0));
        const vec4 d11 = convertTexel(texelFetch(gsTexture, ivec2(x1, y1), 0));
        return mix(mix(d00, d10, fraction.x), mix(d01, d11, fraction.x), fraction.y);
    }
    const vec4 c00 = fetchTexel(corner);
    const vec4 c10 = fetchTexel(corner + ivec2(1, 0));
    const vec4 c01 = fetchTexel(corner + ivec2(0, 1));
    const vec4 c11 = fetchTexel(corner + ivec2(1, 1));
    return mix(mix(c00, c10, fraction.x), mix(c01, c11, fraction.x), fraction.y);
}

// TFX. The GS computes Ct * Cv >> 7 on 0..255 integers, so a vertex colour of
// 0x80 is unity. Both operands arrive here divided by 255, which leaves the
// product short by exactly 255/128 -- not 2, which would over-brighten every
// textured pixel by one part in 255.
const float TFX_SCALE = 255.0 / 128.0;

vec4 applyTextureFunction(vec4 texel, vec4 vertexColor) {
    const uint tfx = params.control.z;
    const bool useTextureAlpha = (params.control.x & FLAG_TCC) != 0u;
    vec4 result;

    if (tfx == TFX_DECAL) {
        result.rgb = texel.rgb;
        result.a = useTextureAlpha ? texel.a : vertexColor.a;
    } else if (tfx == TFX_HIGHLIGHT) {
        result.rgb = texel.rgb * vertexColor.rgb * TFX_SCALE + vertexColor.a;
        result.a = useTextureAlpha ? texel.a + vertexColor.a : vertexColor.a;
    } else if (tfx == TFX_HIGHLIGHT2) {
        result.rgb = texel.rgb * vertexColor.rgb * TFX_SCALE + vertexColor.a;
        result.a = useTextureAlpha ? texel.a : vertexColor.a;
    } else {
        result.rgb = texel.rgb * vertexColor.rgb * TFX_SCALE;
        // Ct * Cv >> 7 as it is, for a target drawn over itself many times.
        if ((params.control.x & FLAG_WHOLE_STEPS) != 0u)
            result.rgb = floor(round(texel.rgb * 255.0) * round(vertexColor.rgb * 255.0) / 128.0) / 255.0;
        // The alpha on integers as the GS has it, At * Av >> 7: rounded, a
        // faint texel under a faint vertex alpha came out 1 instead of 0 and
        // passed an alpha test of A >= 1, writing depth where nothing shows
        // (Rogue Galaxy: added; the transporter's beam hid the trees behind it).
        if (useTextureAlpha && (params.control.x & FLAG_ROUNDED_ALPHA) != 0u) {
            result.a = texel.a * vertexColor.a * TFX_SCALE;
        } else if (useTextureAlpha) {
            const uint at = uint(round(texel.a * 255.0));
            const uint av = uint(round(vertexColor.a * 255.0));
            result.a = float(min((at * av) >> 7u, 255u)) / 255.0;
        } else {
            result.a = vertexColor.a;
        }
    }
    return clamp(result, 0.0, 1.0);
}

bool alphaTestPasses(float alpha) {
    if ((params.control.x & FLAG_ATE) == 0u)
        return true;

    // Compared as the GS does, on 0..255 integers. Its texture function cuts
    // the fraction off (Ct * Cv >> 7), so a texel of 127 under a vertex
    // alpha of 1 is 0 and fails "at least 1": rounded up, a transporter's
    // beam wrote its depth and hid the railing behind it (Rogue Galaxy:
    // changed). 1/512 covers the float's error and is under the product's
    // step, 1/128.
    const int value = int(floor(alpha * 255.0 + 1.0 / 512.0));
    const int reference = int(round(params.fog.w * 255.0));
    switch (params.control.y) {
    case ATST_NEVER: return false;
    case ATST_ALWAYS: return true;
    case ATST_LESS: return value < reference;
    case ATST_LEQUAL: return value <= reference;
    case ATST_EQUAL: return value == reference;
    case ATST_GEQUAL: return value >= reference;
    case ATST_GREATER: return value > reference;
    case ATST_NOTEQUAL: return value != reference;
    }
    return true;
}

#if defined(DQ8_FRAMEBUFFER_FETCH) || defined(DQ8_DESTINATION_COPY)
ivec3 blendOperand(uint selector, ivec3 source, ivec3 destination) {
    return selector == 0u ? source : selector == 1u ? destination : ivec3(0);
}

vec4 loadDestination() {
#ifdef DQ8_FRAMEBUFFER_FETCH
    return subpassLoad(gsDestination);
#else
    // The snapshot is the whole target at its scale, as the attachment is.
    return texelFetch(gsDestinationCopy, ivec2(gl_FragCoord.xy), 0);
#endif
}

vec4 blendPixel(vec4 color) {
    ivec4 source = ivec4(round(color * 255.0));
    ivec4 destination = ivec4(round(loadDestination() * 255.0));
    const uint flags = params.blend.w;
    const uint psm = flags >> 8u;
    const bool ct16 = psm == 2u || psm == 10u;
    if (ct16) {
        destination.rgb = (destination.rgb >> 3) << 3;
        destination.a = destination.a >= 128 ? 128 : 0;
    } else if (psm == 1u) {
        destination.a = 128;
    }
    const uint test = params.blend.z;
    if (psm != 1u && (test & 16384u) != 0u &&
        ((destination.a >= 128) != ((test & 32768u) != 0u)))
        discard;
    if ((flags & 1u) != 0u && ((flags & 4u) == 0u || source.a >= 128)) {
        const uint equation = params.blend.x;
        const uint c = (equation >> 4u) & 3u;
        const int factor = c == 0u ? source.a : c == 1u ? destination.a : int(equation >> 8u);
        const ivec3 a = blendOperand(equation & 3u, source.rgb, destination.rgb);
        const ivec3 b = blendOperand((equation >> 2u) & 3u, source.rgb, destination.rgb);
        const ivec3 d = blendOperand((equation >> 6u) & 3u, source.rgb, destination.rgb);
        source.rgb = (((a - b) * factor) >> 7) + d;
    }
    source.rgb = (flags & 2u) != 0u ? clamp(source.rgb, ivec3(0), ivec3(255)) : (source.rgb & 255);
    if ((flags & 8u) != 0u && psm != 1u)
        source.a |= 128;
    const uvec4 mask = (uvec4(params.blend.y) >> uvec4(0u, 8u, 16u, 24u)) & 255u;
    source = ivec4((uvec4(source) & ~mask) | (uvec4(destination) & mask));
    if (ct16) {
        source.rgb = (source.rgb >> 3) << 3;
        source.a = source.a >= 128 ? 128 : 0;
    }
    return vec4(source) / 255.0;
}
#endif

// Anisotropic filtering, by hand (Rogue Galaxy: added): the textures have no smaller
// levels, so a floor or wall seen at a slant, its pixel's footprint stretched across many
// texels one way, came out shimmering and grainy. Filtered 3D textures (STQ, linear)
// average bilinear taps spread along the footprint's long axis, as many as the player's
// setting allows (control.x from bit 16), up to ANISO_TAPS.
const int ANISO_TAPS = 16;

vec4 sampleTexture() {
    const vec2 texel = pixelTexel();
    const vec2 dx = dFdx(texel), dy = dFdy(texel);
    if ((params.control.x & FLAG_ANISO) == 0u || (params.control.x & FLAG_FST) != 0u ||
        (params.control.x & FLAG_LINEAR) == 0u)
        return sampleTextureAt(texel);
    const float lx = length(dx), ly = length(dy);
    const float major = max(lx, ly), minor = max(min(lx, ly), 1.0e-4);
    // Only where the footprint is both long (past a texel) and stretched.
    const int taps = int(clamp(floor(major / max(minor, 1.0)), 1.0, float(params.control.x >> 16u)));
    if (major <= 1.5 || taps <= 1)
        return sampleTextureAt(texel);
    const vec2 axis = lx >= ly ? dx : dy;
    vec4 sum = vec4(0.0);
    for (int i = 0; i < ANISO_TAPS; ++i) {
        if (i >= taps)
            break;
        const float t = (float(i) + 0.5) / float(taps) - 0.5;
        sum += sampleTextureAt(texel + axis * t);
    }
    return sum / float(taps);
}

#ifdef DQ8_MAP_RELIEF
// Rogue Galaxy's map picture as a flat parchment map, after the Ocarina of Time 3D
// dungeon maps (Rogue Galaxy: added). The picture holds the floor you are on as blue
// rooms with bright cyan walls, the other floors as dim teal outlines, on a clear: the
// corner map's is its panel (FLAG_MAP_PANEL), the full map's and the transporter's
// see-through. Drawn instead: the corner's panel as solid tan parchment; this floor's
// rooms warm orange, deeper along their walls, their outline and inner walls in brown
// ink; the other floors as cream lines. Flat: no relief. The game's art is in blocky
// steps; each kind is read through a small tent filter and cut at half, so the edges
// follow the shape smoothly and are drawn anti-aliased. Offsets are in the picture's own
// texels; the alpha written is the GS's (0x80 opaque).
const float MAP_OPAQUE = 128.0 / 255.0;
const vec3 MAP_INK = vec3(0.33, 0.19, 0.08);

// The map's own art is blue and cyan, without red; an icon drawn into the picture (a
// chest, a person, the objective's star: the port's icons all keep some red) is not map.
// The art's lavender floors (a disc at a junction, strips across a hall): not this
// floor's blue, not an icon, drawn as their own (mapLavender): water.
bool mapLavender(vec4 c) {
    return c.r > 0.30 && c.r < 0.62 && c.g > 0.25 && c.g < 0.55 && c.b > 0.55 && c.a > 0.02;
}

// The port's stairs (square_minimap.cpp): this floor's ground too (mapFloor takes them by
// their blue), so the room's outline runs round them; magenta when they climb left or
// right, darker when up or down.
bool mapStairs(vec4 c) {
    return c.r > 0.5 && c.g < 0.12 && c.b > 0.5 && c.a > 0.02;
}

// Only texels an icon's draw marked (FLAG_MAP_ICON: alpha 255, which the map's own art
// never has, 249 at most): the transporter ring is the very cyan of some maps' walls
// (Vedan, Juraika), and by colour alone those walls were taken for icons, drawn in raw
// cyan without their outline (2026-12-17). Of the marked texels, the colours below, as
// always, so the icons look as they did.
bool mapIcon(vec4 c) {
    // A shore's wall is a cyan with a little red: a wall all the same. Darker, a blue
    // orb's outline (the corner's panel has 0.078 of red).
    return c.a > 249.5 / 255.0 && (c.r > 0.15 || (c.r > 0.088 && c.b < 0.7)) &&
           !(c.r < 0.28 && c.g > 0.75 && c.b > 0.7) && !(c.r > 0.4 && c.g < 0.12 && c.b < 0.12) &&
           !mapLavender(c) && !mapStairs(c);
}

// The map art's own red: the small squares it marks doors with.
// Pure red, and the dark red the Starship Factory's squares are edged with.
bool mapMarker(vec4 c) {
    return c.r > 0.4 && c.g < 0.12 && c.b < 0.12 && c.a > 0.02;
}

// This floor's walkable ground (the art's blue) and its walls (cyan, with their soft edge).
bool mapFloor(vec4 c) {
    return !mapIcon(c) && !mapLavender(c) && !mapMarker(c) && c.b > 0.5 && c.g < 0.30;
}

bool mapWall(vec4 c) {
    return !mapIcon(c) && !mapLavender(c) && !mapMarker(c) && c.b > 0.5 && c.g >= 0.30;
}

bool mapSolid(vec4 c) {
    return !mapIcon(c) && !mapLavender(c) && (c.b > 0.58 || c.g > 0.72);
}

bool mapInked(vec4 c) {
    return !mapIcon(c) && c.g > 0.72;
}

// The Dorgenark, orange on the port's maps: solid, or half see-through where paths run under
// it (Juraika), whose hull was just at mapOther's limit and came out torn (Dah, 2026-12-26).
bool mapShip(vec4 c) {
    return !mapIcon(c) && c.a > 0.02 && c.r > 0.36 && c.g > 0.13 && c.b < 0.52 && c.r > c.b * 1.1;
}

bool mapOther(vec4 c) {
    return !mapIcon(c) && !mapSolid(c) && !mapShip(c) && (c.b > 0.26 || c.g > 0.24);
}

float mapHash(vec2 p) {
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float mapNoise(vec2 p) {
    const vec2 i = floor(p), f = fract(p);
    const vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(mapHash(i), mapHash(i + vec2(1.0, 0.0)), u.x),
               mix(mapHash(i + vec2(0.0, 1.0)), mapHash(i + vec2(1.0, 1.0)), u.x), u.y);
}

// Parchment grain: blotches and fine fibre, about 1.
float mapGrain(vec2 t) {
    const float blotch = mapNoise(t * 0.035) * 0.6 + mapNoise(t * 0.09) * 0.4;
    const float fibre = mapNoise(t * 0.9) * 0.5 + mapNoise(t * 2.3) * 0.5;
    return (0.92 + 0.10 * blotch) * (0.97 + 0.05 * fibre);
}

// Lays `over` on (rgb, a) with coverage k: on the see-through clear it is the colour
// alone, at that coverage.
void mapLayer(inout vec3 rgb, inout float a, vec3 over, float k) {
    rgb = a > 0.0 ? mix(rgb, over, k) : over;
    a += (MAP_OPAQUE - a) * k;
}

// The corner map's floor badge, after Ocarina of Time 3D's (Rogue Galaxy: added): a
// parchment disc with an ink ring and a diamond in it, the floor written on it ("5F",
// "B2F") in rounded strokes. params.region: x the floor (n, -n below ground), yz the
// centre and w the radius, in the picture's texels.
// The distance to an upright or level stroke from a to b, squared off at its ends: the
// strokes meet in square corners, so a 5 reads as a 5 and not an S.
float mapSegment(vec2 p, vec2 a, vec2 b) {
    const vec2 centre = (a + b) * 0.5, extent = abs(b - a) * 0.5;
    const vec2 q = abs(p - centre) - extent;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
}

// A glyph's strokes (seven segments, bit 0 the top, then clockwise, bit 6 the middle):
// the distance from p (in the glyph's box, 0.55 wide and 1 high) to the nearest.
// A slanted stroke, round-ended.
float mapLine(vec2 p, vec2 a, vec2 b) {
    const vec2 pa = p - a, ba = b - a;
    return length(pa - ba * clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0));
}

float mapGlyph(vec2 p, int mask) {
    // A 5 of its own: in seven segments it is an S.
    if (mask == 0x6D) {
        float d = mapSegment(p, vec2(0.0, 0.0), vec2(0.55, 0.0));
        d = min(d, mapSegment(p, vec2(0.0, 0.0), vec2(0.0, 0.46)));
        d = min(d, mapSegment(p, vec2(0.0, 0.46), vec2(0.36, 0.46)));
        d = min(d, mapLine(p, vec2(0.36, 0.46), vec2(0.55, 0.62)));
        d = min(d, mapSegment(p, vec2(0.55, 0.62), vec2(0.55, 0.84)));
        d = min(d, mapLine(p, vec2(0.55, 0.84), vec2(0.38, 1.0)));
        d = min(d, mapSegment(p, vec2(0.0, 1.0), vec2(0.38, 1.0)));
        return d;
    }
    const vec2 A = vec2(0.0, 0.0), B = vec2(0.55, 0.0), C = vec2(0.0, 0.5);
    const vec2 D = vec2(0.55, 0.5), E = vec2(0.0, 1.0), F = vec2(0.55, 1.0);
    float d = 1e9;
    if ((mask & 1) != 0) d = min(d, mapSegment(p, A, B));
    if ((mask & 2) != 0) d = min(d, mapSegment(p, B, D));
    if ((mask & 4) != 0) d = min(d, mapSegment(p, D, F));
    if ((mask & 8) != 0) d = min(d, mapSegment(p, E, F));
    if ((mask & 16) != 0) d = min(d, mapSegment(p, C, E));
    if ((mask & 32) != 0) d = min(d, mapSegment(p, A, C));
    if ((mask & 64) != 0) d = min(d, mapSegment(p, C, (mask == 0x71) ? vec2(0.42, 0.5) : D));
    return d;
}

int mapDigitMask(int digit) {
    const int masks[10] = int[10](0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F);
    return masks[clamp(digit, 0, 9)];
}

void mapBadge(vec2 t, inout vec3 rgb, inout float a) {
    const int floorNumber = int(round(params.region.x));
    const float radius = params.region.w;
    if (floorNumber == 0 || radius <= 0.0)
        return;
    const vec2 q = t - params.region.yz;
    const float d = length(q);
    if (d > radius + 3.0)
        return;
    const float pixel = max(length(vec2(dFdx(t.x), dFdy(t.x))), 1.0e-3);
    // A soft shadow, the disc, its ring and the diamond.
    mapLayer(rgb, a, vec3(0.0), 0.25 * (1.0 - smoothstep(radius, radius + 2.5, d)));
    mapLayer(rgb, a, vec3(0.97, 0.91, 0.75), 1.0 - smoothstep(radius - pixel, radius, d));
    mapLayer(rgb, a, MAP_INK, 1.0 - smoothstep(0.55, 0.55 + pixel, abs(d - (radius - 1.2))));
    const float diamond = abs(abs(q.x) + abs(q.y) - (radius - 2.6));
    mapLayer(rgb, a, MAP_INK * 1.6, 0.55 * (1.0 - smoothstep(0.35, 0.35 + pixel, diamond)) *
                                         (1.0 - smoothstep(radius - 2.6, radius - 1.6, d)));
    // The floor: [B] digits F, centred.
    int glyphs[4] = int[4](0, 0, 0, 0);
    int count = 0;
    const int number = abs(floorNumber);
    if (floorNumber < 0)
        glyphs[count++] = 0x7F; // B
    if (number >= 10)
        glyphs[count++] = mapDigitMask(number / 10);
    glyphs[count++] = mapDigitMask(number % 10);
    glyphs[count++] = 0x71; // F
    const float height = radius * (count > 2 ? 0.62 : 0.78);
    const float advance = height * 0.82;
    const float width = advance * float(count) - height * 0.27;
    const vec2 origin = vec2(-width * 0.5, -height * 0.5);
    float ink = 1e9;
    for (int i = 0; i < 4; ++i) {
        if (i >= count)
            break;
        const vec2 p = (q - origin - vec2(advance * float(i), 0.0)) / height;
        ink = min(ink, mapGlyph(p, glyphs[i]) * height);
    }
    const float stroke = height * 0.085;
    mapLayer(rgb, a, MAP_INK, 1.0 - smoothstep(stroke, stroke + pixel, ink));
}

// A box's signed distance: p from its centre, e its half size.
float mapBox(vec2 p, vec2 e) {
    const vec2 q = abs(p) - e;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
}

// Doors. The map art marks each with a small red square on the wall it opens in; drawn
// instead as a door: a red bar across the opening, ink-edged, with end posts, lying
// along that wall (whichever way the art's walls run on either side of the mark).
void mapDoor(vec2 t, float red, inout vec3 rgb, inout float a) {
    const vec2 base = floor(t) + 0.5;
    // A door reaches about 4 texels from its mark: looks along the axes find one that near.
    vec2 hit = vec2(0.0);
    bool near = red > 0.0;
    for (int k = 0; k < 12 && !near; ++k) {
        const float f = 2.0 * float(k % 3 + 1);
        const int w = k / 3;
        const vec2 dir = w == 0 ? vec2(1.0, 0.0) : w == 1 ? vec2(-1.0, 0.0) : w == 2 ? vec2(0.0, 1.0) : vec2(0.0, -1.0);
        if (mapMarker(sampleTextureAt(base + dir * f))) {
            near = true;
            hit = dir * f;
        }
    }
    if (!near)
        return;
    // The mark: its texels about the one found, their centre and extent.
    vec2 sum = vec2(0.0), lo = vec2(1e9), hi = vec2(-1e9);
    float count = 0.0;
    for (int y = -3; y <= 3; ++y) {
        for (int x = -3; x <= 3; ++x) {
            const vec2 c = base + hit + vec2(float(x), float(y));
            if (mapMarker(sampleTextureAt(c))) {
                sum += c;
                count += 1.0;
                lo = min(lo, c);
                hi = max(hi, c);
            }
        }
    }
    if (count < 0.5)
        return;
    const vec2 extent = hi - lo + 1.0;
    const vec2 centre = 0.5 * (lo + hi);
    // Which way the wall runs: a long thin mark (Gladius Towers' red line across the
    // opening) lies along it; a small square (the Starship Factory, Daytron) sits on it,
    // the wall going on from its sides.
    vec2 along;
    float L;
    if (max(extent.x, extent.y) >= 5.0 && min(extent.x, extent.y) <= 2.0) {
        along = extent.x >= extent.y ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
        L = 0.5 * max(extent.x, extent.y);
    } else {
        float level = 0.0, upright = 0.0;
        for (int k = 2; k <= 6; ++k) {
            const float f = float(k);
            level += (mapWall(sampleTextureAt(centre + vec2(f, 0.0))) ? 1.0 : 0.0) +
                     (mapWall(sampleTextureAt(centre - vec2(f, 0.0))) ? 1.0 : 0.0);
            upright += (mapWall(sampleTextureAt(centre + vec2(0.0, f))) ? 1.0 : 0.0) +
                       (mapWall(sampleTextureAt(centre - vec2(0.0, f))) ? 1.0 : 0.0);
        }
        along = level >= upright ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
        L = 3.2;
    }
    // A double door across the wall's gap (Dah, 2026-11-20; tuned on the art offline,
    // tools: scratchpad maprender2.py): an ink frame, a blue slab whose light top edge
    // catches the eye on the orange rooms, the split between its leaves, a soft shadow.
    // Cream and larger since the water is blue (2026-12-16).
    const vec2 d = t - centre;
    const vec2 q = vec2(dot(d, along), dot(d, vec2(-along.y, along.x)));
    const float pixel = max(length(vec2(dFdx(t.x), dFdy(t.x))), 1.0e-3);
    const float T = 1.5;
    L = max(L, 3.2) + 0.6;
    const float slab = mapBox(q, vec2(L - 0.3, T - 0.3)) - 0.3;
    const float frame = mapBox(q, vec2(L - 0.05, T - 0.05)) - 0.5;
    const float split = mapBox(q, vec2(0.16, T));
    const float shadow = mapBox(q - vec2(0.25, 0.35), vec2(L, T)) - 0.5;
    const float shine = mapBox(q + vec2(0.0, T * 0.35), vec2(L - 0.6, 0.18));
    if (frame > pixel && shadow > 0.6)
        return;
    mapLayer(rgb, a, vec3(0.12, 0.07, 0.03), 0.4 * (1.0 - smoothstep(-0.6, 0.6, shadow)));
    mapLayer(rgb, a, MAP_INK * 0.8, 1.0 - smoothstep(-pixel, pixel, frame));
    mapLayer(rgb, a, vec3(0.98, 0.93, 0.78), 1.0 - smoothstep(-pixel, pixel, slab));
    mapLayer(rgb, a, vec3(1.0), 0.8 * (1.0 - smoothstep(-pixel, pixel, shine)));
    mapLayer(rgb, a, MAP_INK * 0.8, (1.0 - smoothstep(-pixel, pixel, split)) * (1.0 - smoothstep(-pixel, pixel, slab)));
}

// The icons drawn into the picture, at the detail the picture is kept in (several texels
// to each of the GS's) and their edges smoothed here: each of these texels is icon or
// map, whole. rgb the icons' own colour about the pixel, a how much of it they cover.
vec4 mapIconsAt(vec2 t) {
    const float detail = float(max(int(params.misc.y), 1));
    // About a pixel, or one of the picture's texels when that is the larger.
    const vec2 reach = max(vec2(length(dFdx(t)), length(dFdy(t))), vec2(1.0 / detail)) * 0.6;
    vec3 sum = vec3(0.0);
    float covered = 0.0, total = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            const vec2 at = (floor((t + vec2(float(x), float(y)) * reach) * detail) + 0.5) / detail;
            const vec4 c = sampleTextureAt(at);
            const float w = (x == 0 ? 2.0 : 1.0) * (y == 0 ? 2.0 : 1.0);
            total += w;
            if (mapIcon(c)) {
                sum += c.rgb * w;
                covered += w;
            }
        }
    }
    return covered > 0.0 ? vec4(sum / covered, covered / total) : vec4(0.0);
}

// One of the picture's texels, read as sampleTextureAt reads a point draw's (the map's
// draws clamp, and the picture is a CT32 target): without the general path's wrap modes,
// formats and planes, read 16 times a pixel.
vec4 mapTexel(vec2 c) {
    const ivec2 size = ivec2(params.textureSize.xy);
    const int scale = max(int(params.misc.y), 1);
    const ivec2 gs = clamp(ivec2(floor(c + POINT_SAMPLE_BIAS)), ivec2(0), size - 1);
    const ivec2 bound = min(size * scale, textureSize(gsTexture, 0)) - 1;
    return texelFetch(gsTexture, clamp(gs * scale + ivec2(scale / 2), ivec2(0), bound), 0);
}

vec4 mapRelief(vec2 t, bool panel) {
    // Rooms the way modern dungeon maps draw them (tuned offline on the game's own map
    // art against the original, scratchpad maprender2.py): this floor's ground only, its
    // walls gaps of parchment between rooms, one even ink outline each, a thin deeper rim
    // inside, a flat fill. Each texel is told by its exact colour (blends of two made the
    // fringes and specks); the tent over them (1.3 texels) rounds the art's steps.
    // Kept lean (2026-12-17: the full map took 9 ms a frame at 5x, all of it here; the
    // texels kept in an array went to slow memory): each texel read straight into the
    // sums, and a pixel with nothing drawn about it left before the rest (most of the frame).
    const vec2 base = floor(t - 0.5) + 0.5;
    bool any = false, anyIcon = false;
    float room = 0.0, red = 0.0, total = 0.0, other = 0.0, lavender = 0.0, stairs = 0.0, stairsAcross = 0.0, wallNear = 0.0, wall = 0.0;
    float ship = 0.0;
    for (int y = -1; y <= 2; ++y) {
        for (int x = -1; x <= 2; ++x) {
            const vec2 c = base + vec2(float(x), float(y));
            const vec2 k = max(vec2(0.0), 1.0 - abs(c - t) / 1.3);
            const float w = k.x * k.y;
            const vec4 r = mapTexel(c);
            // Nothing drawn: counted, and nothing else.
            if (r.a <= 0.02) {
                total += w;
                continue;
            }
            any = true;
            // Under an icon the map is not known: left out, or an icon reaching past a
            // room's wall got a piece of room and its outline about it.
            if (mapIcon(r)) {
                anyIcon = true;
                continue;
            }
            const bool isStairs = mapStairs(r);
            total += w;
            // mapFloor, mapWall, mapLavender, mapMarker, mapShip and mapOther, each told once.
            const bool isLavender = mapLavender(r);
            const bool isMarker = mapMarker(r);
            const bool blue = !isLavender && !isMarker && r.b > 0.5;
            const bool isWall = blue && r.g >= 0.30;
            const bool solid = !isLavender && (r.b > 0.58 || r.g > 0.72);
            const bool isShip = r.r > 0.36 && r.g > 0.13 && r.b < 0.52 && r.r > r.b * 1.1;
            room += blue && r.g < 0.30 ? w : 0.0;
            lavender += isLavender ? w : 0.0;
            stairs += isStairs ? w : 0.0;
            stairsAcross += isStairs && r.r > 0.85 ? w : 0.0;
            red += isMarker ? w : 0.0;
            other += !solid && !isShip && (r.b > 0.26 || r.g > 0.24) ? w : 0.0;
            wall += isWall ? w : 0.0;
            const vec2 k2 = max(vec2(0.0), 1.0 - abs(c - t) / 2.0);
            wallNear += isWall ? k2.x * k2.y : 0.0;
            // The ship is one big shape: a wider tent, for an even outline.
            ship += isShip ? k2.x * k2.y : 0.0;
        }
    }
    if (!panel && !any && !anyIcon)
        return vec4(0.0);
    // The icons, read about the pixel as they always were; only near one (the taps reach
    // two texels about it, the icons' reads one).
    const vec4 icons = anyIcon ? mapIconsAt(t) : vec4(0.0);
    const float grain = mapGrain(t);
    const vec4 exact = mapTexel(floor(t) + 0.5);
    if (total < 1.0e-3)
        return vec4(icons.rgb, icons.a * MAP_OPAQUE);
    room /= total;
    red /= total;
    lavender /= total;
    other /= total;
    ship *= 0.25; // the wider tent's whole weight is 4
    // The other floors' faint lines, not this floor's walls' soft edge beside a wall.
    if (wallNear > 0.0)
        other = 0.0;

    vec3 rgb = vec3(0.66, 0.53, 0.34) * grain;
    float a = MAP_OPAQUE;
    if (!panel && icons.a <= 0.0 && exact.a <= 0.1 && room <= 0.0 && other <= 0.0 && lavender <= 0.0 && red <= 0.0 && ship <= 0.0)
        return vec4(0.0);
    // On the see-through maps only what is drawn below shows: the art's wall texels
    // around the rooms, filled with parchment, made a blocky rim outside the ink once
    // these maps were drawn solid (2026-12-11).
    if (!panel)
        a = 0.0;

    const float slope = max(length(vec2(dFdx(room), dFdy(room))), 1.0e-4);
    const float aa = max(slope * 0.75, 0.04);
    const float texelPixels = 1.0 / max(length(dFdx(t)), 1.0e-4);
    const float oslope = max(length(vec2(dFdx(other), dFdy(other))), 1.0e-4);
    mapLayer(rgb, a, vec3(0.95, 0.89, 0.72) * grain, smoothstep(0.5 - max(oslope * 0.75, 0.04), 0.5 + max(oslope * 0.75, 0.04), other));

    // The ship: one plain cream hull on every map, inked like the rooms.
    if (ship > 0.0) {
        const float hslope = max(length(vec2(dFdx(ship), dFdy(ship))), 1.0e-4);
        const float haa = max(hslope * 0.75, 0.04);
        // Cut a little low, which closes the last one-texel gaps where paths run under it.
        const float hull = smoothstep(0.36 - haa, 0.36 + haa, ship);
        mapLayer(rgb, a, vec3(0.95, 0.89, 0.72) * grain, hull);
        const float hline = max(0.22 * texelPixels, 1.0);
        mapLayer(rgb, a, MAP_INK, 1.0 - smoothstep(hline - 0.75, hline + 0.75, abs(ship - 0.36) / hslope));
    }

    const float cut = 0.5;
    const float fill = smoothstep(cut - aa, cut + aa, room);
    // The rim: within about a texel of the outline, inward, a deeper orange.
    const float inward = (room - cut) / slope;
    const float rim = 1.0 - smoothstep(0.35 * texelPixels, 1.1 * texelPixels, inward);
    mapLayer(rgb, a, mix(vec3(0.98, 0.72, 0.38), vec3(0.86, 0.47, 0.17), 0.45 * rim) * grain, fill);
    // Stairs: the floor a shade deeper, crossed by its steps in thin ink, close together but
    // never closer than the screen can show (Dah, 2026-12-17: part of the map, no icon).
    if (stairs > 0.0) {
        const float along = stairsAcross > 0.5 * stairs ? t.x : t.y;
        const float apart = clamp(ceil(7.0 / texelPixels), 2.0, 4.0);
        const float edge = abs(fract(along / apart) - 0.5) * apart * texelPixels;
        const float half_ = max(0.16 * texelPixels, 0.7);
        const float covered = fill * smoothstep(0.4, 0.6, stairs / total);
        mapLayer(rgb, a, vec3(0.90, 0.58, 0.28) * grain, covered);
        mapLayer(rgb, a, MAP_INK, 0.85 * covered * (1.0 - smoothstep(half_ - 0.5, half_ + 0.5, edge)));
    }
    // At least a pixel each side: on the small corner map a thinner line faded out.
    const float lineHalf = max(0.22 * texelPixels, 1.0);
    mapLayer(rgb, a, MAP_INK, 1.0 - smoothstep(lineHalf - 0.75, lineHalf + 0.75, abs(room - cut) / slope));
    // The art's thin walls inside a room (the curves that mark stairs, short inner
    // walls): too thin to cut the fill, drawn over it in the same ink.
    mapLayer(rgb, a, MAP_INK, fill * smoothstep(0.22, 0.38, wall / total));
    // Lavender is the art's water (the rivers and lakes of Juraika): a clear blue with a few
    // light ripples, deeper at its banks (Dah, 2026-12-16: "naturally blue", not purple).
    if (lavender > 0.0) {
        const float crest = t.y + 0.9 * sin(t.x * 0.75);
        const float row = floor(crest / 5.0);
        const float ripple = (1.0 - smoothstep(0.25, 0.6, abs(crest - (row + 0.5) * 5.0))) *
                             step(0.45, fract(t.x / 11.0 + row * 0.37));
        const float bank = 1.0 - smoothstep(0.55, 1.0, lavender);
        const vec3 water = mix(vec3(0.27, 0.60, 0.86), vec3(0.16, 0.44, 0.72), bank);
        mapLayer(rgb, a, mix(water, vec3(0.62, 0.84, 0.97), 0.55 * ripple) * grain,
                 smoothstep(0.4, 0.55, lavender));
        const float lslope = max(length(vec2(dFdx(lavender), dFdy(lavender))), 1.0e-4);
        mapLayer(rgb, a, vec3(0.07, 0.24, 0.44),
                 1.0 - smoothstep(lineHalf - 0.75, lineHalf + 0.75, abs(lavender - 0.5) / lslope));
    }
    if (room > 0.02 || red > 0.0 || wallNear > 0.0)
        mapDoor(t, red, rgb, a);
    if (icons.a > 0.0)
        mapLayer(rgb, a, icons.rgb, icons.a);
    if (panel)
        mapBadge(t, rgb, a);
    return vec4(rgb, a);
}

#endif

void main() {
    vec4 color = vColor;
#ifdef DQ8_MAP_RELIEF
    if ((params.control.x & FLAG_TME) != 0u && (params.control.x & FLAG_MAP_RELIEF) != 0u)
        color = applyTextureFunction(mapRelief(pixelTexel(), (params.control.x & FLAG_MAP_PANEL) != 0u), vColor);
    else
#endif
    if ((params.control.x & FLAG_TME) != 0u)
        color = applyTextureFunction(sampleTexture(), vColor);

    if (!alphaTestPasses(color.a))
        discard;

    if ((params.control.x & FLAG_FGE) != 0u)
        color.rgb = mix(params.fog.rgb, color.rgb, vFog);

    // The GS blend factor is A/128, not A/255. Fixed-function blending reads
    // the emitted alpha, so the scale is folded in here; params.misc.x is 1.0
    // whenever the alpha channel is written and must stay exact instead.
#if defined(DQ8_FRAMEBUFFER_FETCH) || defined(DQ8_DESTINATION_COPY)
    outColor = blendPixel(color);
    // A map icon's alpha pass (tested against the picture's alpha, so drawn here).
    if ((params.control.x & FLAG_MAP_ICON) != 0u && color.a > 0.0)
        outColor.a = 1.0;
#else
    const float factor = color.a * params.misc.x;
    if ((params.control.x & FLAG_UP_TO_ONE) != 0u && factor > 1.0)
        discard;
    if ((params.control.x & FLAG_PAST_ONE) != 0u) {
        // Cd + f*(Cs - Cd) = f*Cs - (f-1)*Cd, with ONE / SRC_ALPHA / SUBTRACT
        // (such draws keep the plain path, never dual-source).
        if (factor <= 1.0)
            discard;
        outColor = vec4(min(color.rgb * factor, vec3(1.0)), factor - 1.0);
#ifdef DQ8_DUAL_SOURCE
        outFactor = vec4(factor - 1.0);
#endif
        return;
    }
#ifdef DQ8_DUAL_SOURCE
    outColor = color;
    outFactor = vec4(min(factor, 1.0));
    bool exactAlpha = true;
#else
    outColor = vec4(color.rgb, min(factor, 1.0));
    bool exactAlpha = params.misc.x == 1.0;
#endif
    // FBA: the stored alpha gets its top bit (CT24 stores none). Rogue
    // Galaxy: added; it draws a weapon with alpha 0 and FBA into a layer,
    // then copies only the layer's pixels whose alpha is set. Only an exact
    // alpha is the stored one: a scaled one is a blend factor, and that
    // draw's alpha replay stores it.
    // A map icon drawn into the minimap's picture: marked by its stored alpha.
    if ((params.control.x & FLAG_MAP_ICON) != 0u && color.a > 0.0) {
        outColor.a = 1.0;
        return;
    }
    if ((params.blend.w & 8u) != 0u && (params.blend.w >> 8u) != 1u && exactAlpha)
        outColor.a = float(uint(round(outColor.a * 255.0)) | 128u) / 255.0;
#endif
}
