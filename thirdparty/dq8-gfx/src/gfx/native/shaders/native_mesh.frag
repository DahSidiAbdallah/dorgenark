#version 450

// The native pipeline's mesh draw (Rogue Galaxy: added): the game's texture
// function, alpha test and fog, in its own units (0x80 is 1.0 for colors
// and alphas). Blending is the pipeline's: its source alpha is As / 0x80, at
// most 1. With dual-source blending (DQ8_DUAL_SOURCE) that is the second
// output and the first one's alpha is the one stored, As / 0xFF; without it
// one alpha is both, and only a target holding a mask, whose draws do not
// blend by it, stores As / 0xFF (alpha.y; m_wholeAlpha).
// DQ8_SOLID is for a draw that loses no pixel (no alpha test that can fail):
// with no discard in it, the depth test runs before the shader. DQ8_READS is
// for a draw whose mode.x is known: 0 nothing read (a clear, a shadow's
// volume), 3 a target (a copy, an effect laid over the scene).
layout(set = 2, binding = 0) uniform sampler2D image;
layout(set = 2, binding = 1) uniform sampler2D palette;
layout(set = 2, binding = 2) uniform sampler2D destination; // the target's copy, for its alpha test
layout(set = 3, binding = 0) uniform Material {
    // x: 0 untextured, 1 RGBA, 2 Index8 through the palette, 3 a target
    //    (its alpha stored as A / 0x80, the blend's factor, or whole)
    // y: the texture function (0 modulate, 1 decal, 2 highlight, 3 highlight2)
    // z: the texel's alpha is used (TCC)
    // w: the palette's entries; of an RGBA picture larger than the game's
    //    texture, its texels to each of the game's, a side (else 0)
    uvec4 mode;
    // x: the alpha test (0 always ... the Compare enum), y: its reference,
    // z: whether a failing pixel is discarded, w: fog on
    uvec4 test;
    // x, y: the size the uvs are normalized to (the game's 2^TW, 2^TH);
    // z, w: the texture's own, which an upload may leave smaller (a larger
    // picture's counts the game's texels too)
    vec4 size;
    // x: a channel shuffle (1: alpha's bits 2-7 from green's), y: filtered
    // (bilinear: by hand for what is fetched below; a texture then reads
    // where the GS samples), z: clamp u, w: clamp v
    vec4 blend;
    vec4 fogColor; // 0-1; w: the scale of a draw read on the game's own pixel grid, 0 of any other
    // x: the texel's alpha replaced by this (0-255) when not negative (a
    // CT24 read); y: then 0 where the texel is black (AEM); z: the
    // destination alpha test, 0 none, 1 drawn where the target's alpha is
    // below 0x80, 2 where at least (read from `destination`); w: 0x80 as
    // that target stores it
    vec4 texa;
    // The GS's CLAMP: x, y the u region (min, max), z, w the v region;
    // wrap.x, .y the modes (0 repeat, 1 clamp, 2 region clamp, 3 region
    // repeat). Of a target read while drawn into: x, y its size in host
    // pixels, z the scale. wrap.z: the step of a blend weighted past 1.0
    // (native_meshes.cpp's Over); .w: its weight's FIX + 1, 0 for As.
    uvec4 region;
    uvec4 wrap;
    // x: what a target's alpha is a fraction of, y: what the one written is
    // (128 or 255), z: 1 the one written gets its top bit (FBA), 2 it is 255
    // wherever drawn (an icon in the map's picture), w: the taps an aslant
    // texture may take (anisotropic filtering), 0 for one
    vec4 alpha;
} material;
#ifdef DQ8_SURFACE
// The surface pass (native_meshes.cpp drawSurface; surface_logic.h): x the draw's flags.
layout(set = 3, binding = 1) uniform Surface {
    vec4 flags;
#ifdef DQ8_DETAIL
    // Surface Detail (detail_logic.h): x how strong the grain is, y how deep the bumps (0: none,
    // as on people), z: 1 for a draw blended over what is there by its alpha, 2 blended
    // otherwise, 0 not blended.
    vec4 detail;
    vec4 light; // xyz: the way the light comes from, in the world; w: how dark a stone's own small shadow is
    vec4 scale; // x: the grain's cells to a texel; y: texels to a pixel under which there are no bumps
    vec4 sand;  // xyz: where the eye is; w: how deep the wind's ripples are, 0 where there is no sand
#endif
} surface;
#endif

#ifdef DQ8_MIRROR
// The water's mirror (native_meshes.cpp drawMirror): drawn upside down under the water's level,
// `inWorld` where it really stands, from the eye.
layout(set = 2, binding = 3) uniform sampler2DShadow sunMap;
layout(set = 3, binding = 1) uniform Mirror {
    vec4 plane;       // x: the water's height from the eye; y: 1 for a draw that blends; z: how bright the sun's shadow leaves a thing, 1 for no sun
    vec4 sunAxes[3];  // the sun's map (scene_finish.frag), from the eye
    vec4 sunBoxes[2];
} mirror;
#endif

#ifdef DQ8_READS
#define READS uint(DQ8_READS)
#else
#define READS material.mode.x
#endif

// A 1:1 sprite lands exactly on each texel's edge, where interpolation in
// floats can fall a hair short and read the one before; far below the GS's
// 1/16 of a texel (the GS backend's POINT_SAMPLE_BIAS).
const float kPointBias = 1.0 / 256.0;

int wrapAxis(int a, int size, uint mode, uint lo, uint hi, bool clampOld) {
    if (mode == 2u)
        a = clamp(a, int(lo), int(hi));
    else if (mode == 3u)
        a = (a & int(lo)) | int(hi);
    else
        return clampOld ? clamp(a, 0, size - 1) : int(mod(float(a), float(size)));
    return clamp(a, 0, size - 1);
}

// One texel as the GS addresses it: an index goes through the palette here,
// and TEXA's alpha (CT24, AEM) is the texel's, before any filtering.
int wrapU(int a, ivec2 size) {
    return wrapAxis(a, size.x, material.wrap.x, material.region.x, material.region.y, material.blend.z != 0.0);
}

int wrapV(int a, ivec2 size) {
    return wrapAxis(a, size.y, material.wrap.y, material.region.z, material.region.w, material.blend.w != 0.0);
}

vec4 withTexa(vec4 t) {
    if (material.texa.x >= 0.0)
        t.a = (material.texa.y != 0.0 && floor(t.rgb * 255.0 + 0.5) == vec3(0.0)) ? 0.0 : material.texa.x / 255.0;
    return t;
}

vec4 ofIndex(float r) {
    return withTexa(texelFetch(palette, ivec2(min(int(r * 255.0 + 0.5), int(material.mode.w) - 1), 0), 0));
}

vec4 fetchTexel(ivec2 at) {
    return READS == 2u ? ofIndex(texelFetch(image, at, 0).r) : withTexa(texelFetch(image, at, 0));
}

// The four texels around `p` (in texels, from their middles), weighed.
vec4 fetchFiltered(vec2 p, ivec2 size) {
    vec2 base = floor(p), w = p - base;
    vec4 t00, t10, t01, t11;
    if (READS == 2u && material.wrap.x < 2u && material.wrap.y < 2u) {
        // Four indices in one read, taken at the corner the four texels
        // share, half a texel from any other choice.
        vec4 r = textureGather(image, (base + 1.0) / vec2(size));
        t00 = ofIndex(r.w);
        t10 = ofIndex(r.z);
        t01 = ofIndex(r.x);
        t11 = ofIndex(r.y);
    } else {
        ivec2 a = ivec2(base);
        int x0 = wrapU(a.x, size), x1 = wrapU(a.x + 1, size), y0 = wrapV(a.y, size), y1 = wrapV(a.y + 1, size);
        t00 = fetchTexel(ivec2(x0, y0));
        t10 = fetchTexel(ivec2(x1, y0));
        t01 = fetchTexel(ivec2(x0, y1));
        t11 = fetchTexel(ivec2(x1, y1));
    }
    return mix(mix(t00, t10, w.x), mix(t01, t11, w.x), w.y);
}

// A larger picture's texel on one axis, wrapped: wrapping is of the game's
// texels, so the one `a` lies in is wrapped and its place inside it kept; a
// clamp that moved it leaves it on the edge's outermost one.
int wrapLarger(int a, int scale, int size, uint mode, uint lo, uint hi, bool clampOld) {
    int texel = int(floor((float(a) + 0.5) / float(scale)));
    int wrapped = wrapAxis(texel, size, mode, lo, hi, clampOld);
    int within = a - texel * scale;
    if (mode == 2u || (mode != 3u && clampOld))
        within = texel < wrapped ? 0 : texel > wrapped ? scale - 1 : within;
    return wrapped * scale + within;
}

// A region of a larger picture, filtered across the picture's own texels.
vec4 fetchLarger(vec2 texel, ivec2 size) {
    int scale = int(material.mode.w);
    bool linear = material.blend.y != 0.0;
    vec2 p = linear ? texel * float(scale) - 0.5 : (texel + kPointBias) * float(scale);
    ivec2 base = ivec2(floor(p));
    vec2 w = p - floor(p);
    vec4 t[4];
    for (int i = 0; i < (linear ? 4 : 1); ++i) {
        ivec2 a = base + ivec2(i & 1, i >> 1);
        t[i] = texelFetch(image,
                          ivec2(wrapLarger(a.x, scale, size.x, material.wrap.x, material.region.x, material.region.y,
                                           material.blend.z != 0.0),
                                wrapLarger(a.y, scale, size.y, material.wrap.y, material.region.z, material.region.w,
                                           material.blend.w != 0.0)),
                          0);
    }
    return linear ? mix(mix(t[0], t[1], w.x), mix(t[2], t[3], w.x), w.y) : t[0];
}

// A filtered read of a target whose black texels are transparent (CT24 with
// AEM: a character's layer, laid over the frame): the GS decides that texel
// by texel, before the filter, so an edge fades out. Decided after it, the
// edge is the color mixed with black, drawn solid: a dark outline.
vec4 filterLayer(vec2 texel) {
    ivec2 size = textureSize(image, 0);
    // Most of a layer is empty. (Read inside its edges, as below: past them
    // the sampler may repeat.)
    vec2 edge = 0.5 / vec2(size);
    if (texture(image, clamp(texel / material.size.zw, edge, 1.0 - edge)).rgb == vec3(0.0))
        return vec4(0.0);
    vec2 p = texel * vec2(size) / material.size.zw - 0.5;
    ivec2 base = ivec2(floor(p));
    vec2 w = p - floor(p);
    vec4 t[4];
    for (int i = 0; i < 4; ++i) {
        t[i] = texelFetch(image, clamp(base + ivec2(i & 1, i >> 1), ivec2(0), size - 1), 0);
        t[i].a = floor(t[i].rgb * 255.0 + 0.5) == vec3(0.0) ? 0.0 : material.texa.x / 255.0;
    }
    return mix(mix(t[0], t[1], w.x), mix(t[2], t[3], w.x), w.y);
}

// One read of a texture (not a target), at `texel` of the game's; `fetched`:
// by hand, as the GS addresses it (a region, a tile of a sheet, or an index,
// which is not a color, so filtering comes after the palette, as on the GS).
vec4 readTexture(vec2 texel, bool fetched) {
    if (!fetched)
        return texture(image, (material.blend.y == 0.0 ? texel + kPointBias : texel) / material.size.zw);
    ivec2 size = ivec2(material.size.zw);
    if (READS == 1u && material.mode.w > 1u)
        return fetchLarger(texel, size);
    if (material.blend.y != 0.0)
        return fetchFiltered(texel - 0.5, size);
    ivec2 a = ivec2(floor(texel + kPointBias));
    return fetchTexel(ivec2(wrapU(a.x, size), wrapV(a.y, size)));
}

// Anisotropic filtering, by hand (gs_draw.frag's sampleTexture): a floor or
// wall seen aslant takes several reads along its pixel's longer side.
vec4 readAslant(vec2 texel, vec2 dx, vec2 dy, bool fetched) {
    float lx = length(dx), ly = length(dy);
    float major = max(lx, ly), minor = max(min(lx, ly), 1.0e-4);
    int taps = int(clamp(floor(major / max(minor, 1.0)), 1.0, material.alpha.w));
    if (major <= 1.5 || taps <= 1)
        return readTexture(texel, fetched);
    vec2 axis = lx >= ly ? dx : dy;
    vec4 sum = vec4(0.0);
    for (int i = 0; i < taps; ++i)
        sum += readTexture(texel + axis * ((float(i) + 0.5) / float(taps) - 0.5), fetched);
    return sum / float(taps);
}

layout(location = 0) in vec2 inUv;
layout(location = 1) noperspective in vec4 inColor;
layout(location = 2) noperspective in float inFog;
#if defined(DQ8_SURFACE) || defined(DQ8_MIRROR)
layout(location = 3) in vec3 inWorld; // native_mesh.vert: the place in the world, from the eye
#endif
#ifdef DQ8_SURFACE
layout(location = 4) in vec4 inWay; // the smooth way, as long as it holds
#endif
#ifdef DQ8_DUAL_SOURCE
layout(location = 0, index = 0) out vec4 outColor;
layout(location = 0, index = 1) out vec4 outFactor;
#else
layout(location = 0) out vec4 outColor;
#endif
#ifdef DQ8_DETAIL
layout(location = 1) out vec4 outDetail; // r: detailStored; a: how much of it covers what is there

float latticeNoise(ivec2 p) {
    uint h = uint(p.x) * 0x9E3779B1u ^ uint(p.y) * 0x85EBCA77u;
    h ^= h >> 15;
    h *= 0x2C1B3C6Du;
    h ^= h >> 12;
    h *= 0x297A2D39u;
    h ^= h >> 15;
    return float(h >> 8) / 8388607.5 - 1.0;
}

float valueNoise(vec2 p) {
    vec2 base = floor(p), w = p - base;
    w = w * w * (3.0 - 2.0 * w);
    ivec2 at = ivec2(base);
    return mix(mix(latticeNoise(at), latticeNoise(at + ivec2(1, 0)), w.x),
               mix(latticeNoise(at + ivec2(0, 1)), latticeNoise(at + ivec2(1, 1)), w.x), w.y);
}

float grainLeft(float cells) { return 1.0 - smoothstep(0.35, 0.6, cells); }

float bumpLight(vec3 n, vec3 v) {
    float round_ = 0.5 + 0.5 * dot(n, surface.light.xyz);
    return 0.35 + round_ * round_ + 0.2 * max(dot(n, v), 0.0);
}

// Out of the smaller copy given (mip_logic.h): this is asked in branches, where the GPU cannot
// find it itself, and it costs less than telling the steps.
float heightAt(vec2 texel, bool fetched, float level) {
    vec3 t = fetched ? readTexture(texel, true).rgb : textureLod(image, texel / material.size.zw, level).rgb;
    return dot(t, vec3(0.299, 0.587, 0.114));
}

// What the picture is multiplied by here (detail_logic.h). `n`: the way the triangle faces, to
// the eye; `texel` and its steps across a pixel, and the place's.
float detailFactor(vec3 n, vec3 placeX, vec3 placeY, vec2 texel, vec2 texelX, vec2 texelY) {
    float far = length(inWorld);
    float grain = surface.detail.x * (1.0 - smoothstep(200.0, 600.0, far));
    float bumps = surface.detail.y * (1.0 - smoothstep(600.0, 1800.0, far));
    if (READS == 0u || grain + bumps <= 0.0)
        return 1.0;
    // How the texture lies on the surface: its texels' steps along it (after Mikkelsen).
    vec3 r1 = cross(placeY, n), r2 = cross(n, placeX);
    float det = dot(placeX, r1);
    if (det == 0.0)
        return 1.0;
    vec3 alongU = (texelX.x * r1 + texelY.x * r2) / det, alongV = (texelX.y * r1 + texelY.y * r2) / det;
    float area = length(cross(alongU, alongV)), sides = length(alongU) * length(alongV);
    // A texture smeared along one line has no grain or bumps of its own.
    float mapped = sides > 0.0 ? smoothstep(0.02, 0.1, area / sides) : 0.0;
    if (mapped <= 0.0)
        return 1.0;
    float texels = max(length(texelX), length(texelY));
    float factor = 1.0;
    if (grain > 0.0) {
        // Of one size on every surface, however large its texture lies there: a cell some 4 cm
        // (0.8 units) wide and one half of that, each going over into the next doubling and never
        // stepping, or it would blink where a step falls.
        float level = clamp(log2(max(sqrt(area), 1.0e-4) / (0.8 * surface.scale.x)), -6.0, 6.0);
        float whole = floor(level), over = level - whole, size = surface.scale.x * exp2(whole), sum = 0.0;
        vec3 weight = vec3(0.6 * (1.0 - over), 0.4 + 0.2 * over, 0.4 * over);
        for (int i = 0; i < 3; ++i) {
            float left = weight[i] * grainLeft(texels * size);
            if (left * grain > 0.002) // less is no step of the picture's
                sum += left * valueNoise(texel * size + 17.0 * float(i));
            size *= 2.0;
        }
        factor += grain * mapped * sum;
    }
#ifndef DQ8_SOLID
    // Leaves and bars: beside a hole the texture is black, which is no hollow.
    if (material.test.x != 0u)
        bumps = 0.0;
#endif
    // Read unfiltered, a texel is a step and not a slope.
    bumps *= material.blend.y * mapped * smoothstep(surface.scale.y, 2.0 * surface.scale.y, texels) *
             (1.0 - smoothstep(1.5, 3.0, texels));
    if (bumps > 0.02 * surface.detail.y) {
        bool fetched = READS == 2u || material.wrap.x >= 2u || material.wrap.y >= 2u;
        // Twice: next to it, the scratches and the mortar; and three texels off, whole stones,
        // frames and ledges, which is what gives a wall its depth.
        float fine = log2(max(texels, 1.0)), broad = log2(max(texels, 3.0));
        vec4 close = vec4(heightAt(texel + vec2(1.0, 0.0), fetched, fine), heightAt(texel - vec2(1.0, 0.0), fetched, fine),
                          heightAt(texel + vec2(0.0, 1.0), fetched, fine), heightAt(texel - vec2(0.0, 1.0), fetched, fine));
        // The far ones out of the texture's smaller copies: a single texel's noise is no stone.
        // Not on Medium, which shows neither stones nor grooves.
        vec4 wide = close;
        if (surface.scale.z + surface.scale.w > 0.0)
            wide = vec4(heightAt(texel + vec2(3.0, 0.0), fetched, broad), heightAt(texel - vec2(3.0, 0.0), fetched, broad),
                        heightAt(texel + vec2(0.0, 3.0), fetched, broad), heightAt(texel - vec2(0.0, 3.0), fetched, broad));
        vec2 slope = 0.35 * (close.xz - close.yw) + surface.scale.z * 0.5 * (wide.xz - wide.yw);
        // Without the faint noise a texture of few colours has (detail_logic.h slopeKept), and by its
        // closer side where it is stretched, or that noise stands out as stripes along the wall.
        slope *= slope * slope / (slope * slope + 0.0016);
        vec3 leaning = normalize(n - bumps * (slope.x * alongU + slope.y * alongV) / max(length(alongU), length(alongV)));
        vec3 eye = -normalize(inWorld);
        float lit = bumpLight(leaning, eye) / bumpLight(n, eye);
        // A groove lies lower than what is round it, and little light gets in, whichever way the sun is.
        float mean = dot(wide, vec4(0.25));
        float groove = (dot(close, vec4(0.25)) - mean) / max(mean, 0.15);
        groove *= groove * groove / (groove * groove + 0.0036);
        lit *= 1.0 + surface.scale.w * bumps * (groove < 0.0 ? groove : 0.4 * groove);
        // What stands higher towards the light throws a small shadow here.
        vec2 way = vec2(dot(surface.light.xyz, alongU), dot(surface.light.xyz, alongV));
        float slant = length(way) / max(length(alongU), length(alongV));
        if (surface.light.w > 0.0 && far < 700.0 && slant > 0.1) {
            way /= length(way);
            float here = dot(close, vec4(0.25)), over = 0.0;
            for (int i = 0; i < 3; ++i) {
                float on = 2.0 + 2.5 * float(i);
                over = max(over, heightAt(texel + way * on, fetched, max(fine, 0.7)) - here - 0.012 * on);
            }
            lit *= 1.0 - surface.light.w * smoothstep(0.1, 0.5, slant) * smoothstep(0.03, 0.22, over) * (1.0 - smoothstep(400.0, 700.0, far)) *
                             min(bumps / max(surface.detail.y, 1.0e-3), 1.0);
        }
        factor *= clamp(lit, 0.45, 1.55);
    }
    return factor;
}

// Ripples the wind leaves on sand, some 30 cm from one to the next, across its way; never where a
// pixel takes in too much of one to show it.
float ripples(vec3 n, vec3 placeX, vec3 placeY) {
    float level = smoothstep(0.55, 0.85, abs(n.y));
    if (surface.sand.w <= 0.0 || level <= 0.0)
        return 1.0;
    vec2 at = inWorld.xz + surface.sand.xz, wind = vec2(0.8, 0.6);
    float bend = 1.9 * sin(dot(at, vec2(-0.031, 0.043))) + 1.1 * sin(dot(at, vec2(0.071, 0.052)) + 1.3) + 0.5 * sin(dot(at, vec2(-0.13, 0.17)));
    float phase = dot(at, wind) * 1.05 + bend, wide = length(vec2(dot(placeX.xz, wind), dot(placeY.xz, wind))) * 1.05;
    float show = level * (1.0 - smoothstep(0.7, 1.9, wide)) * (1.0 - smoothstep(500.0, 900.0, length(inWorld)));
    if (show <= 0.0)
        return 1.0;
    // Deep in places, all but gone in others.
    show *= 0.35 + 0.65 * smoothstep(-0.6, 0.8, sin(dot(at, vec2(0.013, 0.009))) + sin(dot(at, vec2(-0.008, 0.017)) + 2.0));
    float lean = cos(phase) + 0.35 * cos(2.0 * phase + 0.6);
    float faces = dot(normalize(surface.light.xz + vec2(1.0e-4)), wind);
    return 1.0 - surface.sand.w * show * lean * (faces < 0.0 ? -1.0 : 1.0) * (0.55 + 0.45 * abs(faces));
}
#endif

bool passes(uint compare, float a, float ref) {
    switch (compare) {
    case 0u: return true;
    case 1u: return false;
    case 2u: return a < ref;
    case 3u: return a <= ref;
    case 4u: return a == ref;
    case 5u: return a >= ref;
    case 6u: return a > ref;
    default: return a != ref;
    }
}

void main() {
    // In the game's texels, where the GS samples this pixel: the host
    // samples at n + 0.5, the GS at its integer coordinates, so the vertex
    // shader moves every draw half a host pixel right and down (the GS
    // backend's kSampleOffset). A filtered copy of a target too: its texels
    // are given half a texel in, so at 1x it reads each one at its middle,
    // where between two it blurred (the shadows, the characters' edges).
    vec2 texel = inUv * material.size.xy;
    vec2 acrossX = dFdx(texel), acrossY = dFdy(texel);
#ifdef DQ8_SURFACE
    // The triangle's own lean, before any discard, where the derivatives are defined.
    vec3 surfaceX = dFdx(inWorld), surfaceY = dFdy(inWorld);
#ifdef DQ8_DETAIL
    vec2 detailAt = texel;
#endif
#endif
    // An unfiltered sprite with its texels given in integers (the text, the
    // icons) reads, on every host pixel of a game pixel, the texel the GS
    // reads for that one. Between them lies what the console never shows: a
    // sprite squeezed to one row showed the middle of its digit (a light
    // dash by each item). Taken before any discard, where the derivatives
    // are defined.
    if (READS != 0u && material.fogColor.w > 0.0) {
        // Divided at the pixel's middle, never near a whole number: rounded
        // down at its edge, plane 0 at 3x was a whole pixel off.
        float s = material.fogColor.w;
        vec2 plane = floor(gl_FragCoord.xy) - s * floor(gl_FragCoord.xy / s);
        texel -= dFdx(texel) * plane.x + dFdy(texel) * plane.y;
        // A target near its own size (the map, laid over the screen with a
        // texel and a half to spare): the game pixel whole, each host pixel
        // of it in its place, or a line lost or gained a row of its two.
        if (READS == 3u)
            texel = floor(texel + kPointBias) + (plane + 0.5) / s;
    }
#ifndef DQ8_SOLID
    if (material.texa.z > 0.0) {
        bool high = texelFetch(destination, ivec2(gl_FragCoord.xy), 0).a >= material.texa.w;
        if (high != (material.texa.z > 1.5))
            discard;
    }
#endif
    // The vertex color as the GS takes it: truncated to integers 0-255. The
    // same value at the three corners can come back a hair short of it, and
    // an alpha of 1 (a transporter's beam, which hides what is drawn later
    // behind it) would be 0.
    vec4 f = clamp(floor(inColor + 1.0 / 256.0), 0.0, 255.0);
    vec4 c = f;
#if defined(DQ8_DETAIL) && defined(DQ8_SOLID)
    // Nothing is discarded, so the colour is worked out only for how much a layer covers.
    if (READS != 0u && surface.detail.z == 1.0) {
#else
    if (READS != 0u) {
#endif
        vec4 t;
        // A region (a tile of a sheet) is fetched as the GS addresses it.
        bool region = READS != 3u && (material.wrap.x >= 2u || material.wrap.y >= 2u);
        bool fetched = READS == 2u || region;
        if (READS != 3u) {
            t = material.alpha.w > 1.0 ? readAslant(texel, acrossX, acrossY, fetched) : readTexture(texel, fetched);
        } else {
            // The copy of a target read while drawn into can be larger than
            // it, with another's pixels past its edge.
            if (material.region.z != 0u)
                texel = min(texel, (vec2(material.region.xy) - 0.5) / float(material.region.z));
            bool point = material.blend.y == 0.0;
            fetched = !point && material.texa.x >= 0.0 && material.texa.y != 0.0;
            t = fetched ? filterLayer(texel)
                        : texture(image, (point ? texel + kPointBias : texel) / material.size.zw);
        }
        bool target = READS == 3u && !fetched;
        t = vec4(floor(t.rgb * 255.0 + 0.5), floor(t.a * (target ? material.alpha.x : 255.0) + 0.5));
        if (material.texa.x >= 0.0 && !fetched)
            t.a = (material.texa.y != 0.0 && t.rgb == vec3(0.0)) ? 0.0 : material.texa.x;
        if (material.blend.x == 1.0)
            t.a = float((uint(t.g) & 0xFCu) | (uint(t.a) & 3u));
        bool tcc = material.mode.z != 0u;
        uint fn = material.mode.y;
        if (fn == 1u) {
            c.rgb = t.rgb;
            c.a = tcc ? t.a : f.a;
        } else {
            c.rgb = floor(f.rgb * t.rgb / 128.0);
            if (fn >= 2u)
                c.rgb += f.a;
            if (fn == 0u)
                c.a = tcc ? floor(f.a * t.a / 128.0) : f.a;
            else if (fn == 2u)
                c.a = tcc ? t.a + f.a : f.a;
            else
                c.a = tcc ? t.a : f.a;
        }
        c = min(c, 255.0);
    }
#ifndef DQ8_SOLID
    if (!passes(material.test.x, c.a, float(material.test.y)) && material.test.z != 0u)
        discard;
#endif
    if (material.test.w != 0u) {
        float k = clamp(floor(inFog), 0.0, 255.0) / 255.0;
        c.rgb = mix(material.fogColor.rgb * 255.0, c.rgb, k);
    }
    // FBA: only what is stored. A weapon is drawn into its layer with alpha
    // 0 and FBA, and the layer is laid over the frame where alpha is set.
    float stored = material.alpha.z != 0.0 && c.a < 128.0 ? c.a + 128.0 : c.a;
    if (material.alpha.z > 1.5)
        stored = c.a > 0.0 ? 255.0 : 0.0;
    outColor = vec4(c.rgb / 255.0, stored / material.alpha.y);
#ifdef DQ8_DUAL_SOURCE
    outFactor = vec4(min(c.a / 128.0, 1.0));
#endif
    uint step = material.wrap.z;
    if (step != 0u) {
        float weight = (material.wrap.w != 0u ? float(material.wrap.w - 1u) : c.a) / 128.0;
#ifndef DQ8_SOLID
        if (step >= 2u && step <= 4u && (weight > 1.0) != (step > 2u))
            discard;
#endif
        vec3 weighted = outColor.rgb * weight;
        // Cs * As >> 7, as the GS: the game's glow starts here, and what is
        // added to itself twenty times after makes seven of every step.
        if (step == 1u)
            weighted = floor(floor(c.rgb + 1.0 / 512.0) * weight + 1.0 / 512.0) / 255.0;
        if (step == 3u)
            outColor = vec4(max(weighted - 1.0, 0.0), weight - 1.0);
        else if (step != 2u)
            outColor.rgb = min(weighted, 1.0);
    }
#ifdef DQ8_MIRROR
    // What lies under the water is not in its mirror.
    if (inWorld.y < mirror.plane.x)
        discard;
    if (mirror.plane.z < 1.0) {
        vec4 at = vec4(inWorld, 1.0);
        vec2 on = vec2(dot(mirror.sunAxes[0], at), dot(mirror.sunAxes[1], at));
        float far = dot(mirror.sunAxes[2], at);
        for (int box = 0; box < 2; ++box) {
            vec2 b = (on - mirror.sunBoxes[box].xy) * mirror.sunBoxes[box].z;
            if (max(abs(b.x), abs(b.y)) < 0.98) {
                float lit = textureLod(sunMap, vec3((b.x * 0.5 + 0.5 + float(box)) * 0.5, b.y * 0.5 + 0.5, far - 0.0005), 0.0);
                outColor.rgb *= mix(mirror.plane.z, 1.0, lit);
                break;
            }
        }
    }
    // Its alpha: how much of the mirror it covers.
    outColor.a = mirror.plane.y > 0.5 ? min(c.a / 128.0, 1.0) : 1.0;
    outColor.rgb *= outColor.a;
#endif
#ifdef DQ8_SURFACE
    // Not the colour: what this pixel's triangle is (surface_logic.h). Every discard above
    // is the scene's own, so a pixel this draw lost there is lost here too.
    vec3 lean = cross(surfaceX, surfaceY);
    float size = length(lean);
    uint flags = uint(surface.flags.x + 0.5);
    vec2 packed = vec2(0.0);
#ifdef DQ8_DETAIL
    float factor = 1.0;
    vec2 smoothWay = vec2(0.0);
#endif
    if (size > 1.0e-12 * max(dot(inWorld, inWorld), 1.0)) {
        vec3 n = lean / size;
        if (dot(n, -inWorld) < 0.0)
            n = -n;
#ifdef DQ8_DETAIL
        // READS 3 is another target's picture, no texture of the scenery's.
        if (READS < 3u)
            factor = detailFactor(n, surfaceX, surfaceY, detailAt, acrossX, acrossY) * ripples(n, surfaceX, surfaceY);
        // As smooth as the corners say, for the light laid on by it (scene_finish.frag form()).
        vec3 s = dot(inWay.xyz, n) < 0.0 ? -inWay.xyz : inWay.xyz;
        s += n * max(1.0 - inWay.w, 0.0);
        s = dot(s, s) > 1.0e-4 ? s : n;
        s /= abs(s.x) + abs(s.y) + abs(s.z);
        if (s.z < 0.0)
            s.xy = (1.0 - abs(s.yx)) * vec2(s.x >= 0.0 ? 1.0 : -1.0, s.y >= 0.0 ? 1.0 : -1.0);
        smoothWay = max(s.xy * 0.5 + 0.5, vec2(1.0 / 255.0)); // 0: none
#endif
        n /= abs(n.x) + abs(n.y) + abs(n.z);
        if (n.z < 0.0)
            n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
        packed = n.xy * 0.5 + 0.5;
    } else {
        flags &= ~1u; // too thin to tell: the depth's normal
    }
    float fogged = material.test.w != 0u ? clamp(floor(inFog), 0.0, 255.0) / 255.0 : 1.0;
    outColor = vec4(packed, fogged, float(flags) / 255.0);
#ifdef DQ8_DETAIL
    float covers = surface.detail.z == 0.0 ? 1.0 : surface.detail.z == 1.0 ? min(c.a / 128.0, 1.0) : 0.0;
    outDetail = vec4(factor * (128.0 / 255.0), smoothWay, covers);
#endif
#endif
}
