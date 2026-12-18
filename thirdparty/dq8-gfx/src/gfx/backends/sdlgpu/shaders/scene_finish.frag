#version 450

// The scene's last pass, before the game draws its menus and hints over it (Rogue Galaxy:
// added): edges smoothed as FXAA does (after Timothy Lottes's console version), and times
// the ambient occlusion (scene_ao.frag). Without the smoothing the pass only gives the
// factor, and its blending multiplies the frame by it.
layout(set = 2, binding = 0) uniform sampler2D frame; // a copy of it, linear
layout(set = 2, binding = 1) uniform sampler2D occlusion;
layout(set = 2, binding = 2) uniform sampler2D depth;
layout(set = 3, binding = 0) uniform SceneParams {
    vec4 projection; // as in scene_ao.frag
    vec4 centre;     // w: sharpening + 100 * scale
    vec4 sizes;      // x: occlusion pixels to a frame pixel; y: 2 smoothing, 1 the copy as it is, 0 the occlusion alone multiplied; z: occlusion, w: the occlusion alone (0 or 1)
    vec4 bounds;     // in the frame's pixels
} params;
layout(location = 0) out vec4 outColor;

const float DEPTH_RANGE = 4000.0;

float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }

vec3 at(vec2 pixel) {
    pixel = clamp(pixel, params.bounds.xy + 0.5, params.bounds.zw - 0.5);
    return textureLod(frame, pixel / vec2(textureSize(frame, 0)), 0.0).rgb;
}

vec3 smoothed(vec2 p) {
    vec3 here = at(p);
    float m = luma(here);
    float nw = luma(at(p + vec2(-1.0, -1.0))), ne = luma(at(p + vec2(1.0, -1.0)));
    float sw = luma(at(p + vec2(-1.0, 1.0))), se = luma(at(p + vec2(1.0, 1.0)));
    float low = min(m, min(min(nw, ne), min(sw, se))), high = max(m, max(max(nw, ne), max(sw, se)));
    if (high - low < max(0.04, high * 0.125))
        return here;
    vec2 way = vec2(-((nw + ne) - (sw + se)), (nw + sw) - (ne + se));
    float least = 1.0 / (min(abs(way.x), abs(way.y)) + max((nw + ne + sw + se) * 0.03125, 0.0078125));
    way = clamp(way * least, vec2(-8.0), vec2(8.0));
    vec3 a = 0.5 * (at(p + way * (1.0 / 3.0 - 0.5)) + at(p + way * (2.0 / 3.0 - 0.5)));
    vec3 b = 0.5 * a + 0.25 * (at(p - way * 0.5) + at(p + way * 0.5));
    float lb = luma(b);
    return lb < low || lb > high ? a : b;
}

float unpacked(vec4 c) { return (round(c.g * 255.0) + c.b) / 255.0 * DEPTH_RANGE; }

// The four nearest, each by how near it is on the picture and in depth.
float open(vec2 p) {
    float z = texelFetch(depth, ivec2(p), 0).r * params.centre.z, over = z - params.projection.x;
    if (z < 1.0 || over * params.projection.y <= 0.0)
        return 1.0;
    float w = min(params.projection.y / over, DEPTH_RANGE);
    vec2 q = p * params.sizes.x - 0.5;
    ivec2 base = ivec2(floor(q)), last = textureSize(occlusion, 0) - 1;
    vec2 f = q - vec2(base);
    float sum = 0.0, total = 0.0;
    for (int i = 0; i < 4; ++i) {
        ivec2 o = ivec2(i & 1, i >> 1);
        vec4 c = texelFetch(occlusion, clamp(base + o, ivec2(0), last), 0);
        vec2 s = mix(1.0 - f, f, vec2(o));
        float weight = (s.x * s.y + 1.0e-3) / (0.05 + abs(unpacked(c) - w) / (1.0 + w * 0.01));
        sum += c.r * weight;
        total += weight;
    }
    return sum / total;
}

// Sharpening, as AMD's contrast-adaptive sharpening does it in short: the pixel pushed
// away from its four neighbours' mean, never past the brightest or darkest of them, and
// less where they already differ much, so edges do not ring. `step` keeps it on the
// game's own detail at higher resolutions (a host pixel is a fraction of a GS pixel).
vec3 sharpened(vec2 p, vec3 c, float amount, float step) {
    vec3 n = at(p + vec2(0.0, -step)), s = at(p + vec2(0.0, step));
    vec3 e = at(p + vec2(step, 0.0)), w = at(p + vec2(-step, 0.0));
    vec3 low = min(c, min(min(n, s), min(e, w))), high = max(c, max(max(n, s), max(e, w)));
    vec3 room = min(low, 1.0 - high) / max(high, vec3(1.0e-3));
    vec3 k = amount * sqrt(clamp(room, 0.0, 1.0));
    // A little past the neighbours (a tenth of their spread): held to them exactly, it
    // was too faint to see at 5x (2026-12-18); much more rings.
    vec3 spread = 0.1 * (high - low);
    return clamp(c + k * (c - 0.25 * (n + s + e + w)), max(low - spread, 0.0), min(high + spread, 1.0));
}

void main() {
    vec2 p = gl_FragCoord.xy;
    vec3 color = vec3(1.0);
    if (params.sizes.w < 0.5 && params.sizes.y > 0.5) {
        color = params.sizes.y > 1.5 ? smoothed(p) : at(p);
        float extras = params.centre.w;
        float scale = floor(extras / 100.0), sharpen = mod(extras, 10.0);
        // About one GS pixel: the game's detail, bilinear at higher scales, spreads that far.
        float step = max(1.0, floor(scale * 0.8));
        if (sharpen > 0.5)
            color = sharpened(p, color, sharpen > 1.5 ? 1.6 : 0.9, step);
    }
    // Occlusion fades out on bright pixels: a spell's glow and the light it throws are
    // drawn over the scene, and shaded by the walls and floor behind them they showed
    // dark smears across the effect (Dah 2026-12-18, a special move's sandy light).
    if (params.sizes.z > 0.5) {
        float shade = open(p);
        float light = max(color.r, max(color.g, color.b));
        color *= mix(shade, 1.0, smoothstep(0.7, 0.95, light));
    }
    outColor = vec4(color, 1.0);
}
