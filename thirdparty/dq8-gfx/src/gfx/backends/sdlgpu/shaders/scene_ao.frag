#version 450

// Ambient occlusion from the scene's depth (Rogue Galaxy: added): pass 0 finds how much of
// each point's surroundings is closed in, after McGuire's Scalable Ambient Obscurance, with
// the depth kept beside it; pass 1 averages that over 4x4, which is the size of the sampling
// pattern, but not across a step in depth.
//
// Out: r how open the point is, g and b its depth over DEPTH_RANGE in 16 bits.
layout(set = 2, binding = 0) uniform sampler2D source; // pass 0: the depth; 1: pass 0's
layout(set = 2, binding = 1) uniform sampler2D surface; // pass 0: native_meshes.cpp drawSurface's, with surfaceOn
layout(set = 3, binding = 0) uniform SceneParams {
    vec4 projection; // a, b (the depth buffer's z = a + b / distance), focal length x, y
    vec4 centre;     // x, y in GS pixels, the buffer's highest z, pass
    vec4 sizes;      // GS pixels a pixel here covers, the depth's pixels to a GS pixel, samples, strength
    vec4 bounds;     // the scene's rectangle in GS pixels: left, top, right, bottom
    vec4 axes[3];    // the view's right, down and ahead in the world (for the surface's normals)
    vec4 surfaceOn;  // x: 1 with the surface pass's picture; 0: the normals from the depth, as before; y: the depth's pixels to a GS pixel, when it is scene_depth.frag's; z: how dark the wide shade is, 0 without
} params;
layout(location = 0) out vec4 outColor;

const float DEPTH_RANGE = 4000.0;
const float RADIUS = 18.0; // 0.9 m
const float WIDE = 64.0;   // 3.2 m
const float FADE_FROM = 900.0, FADE_TO = 1800.0;

float distanceAt(vec2 gs) {
    gs = clamp(gs, params.bounds.xy + 0.5, params.bounds.zw - 0.5);
    float z = texelFetch(source, ivec2(gs * (params.surfaceOn.y > 0.0 ? params.surfaceOn.y : params.sizes.y)), 0).r * params.centre.z;
    float over = z - params.projection.x;
    // Nothing was drawn here (the sky): as far as can be.
    return z < 1.0 || over * params.projection.y <= 0.0 ? 1.0e6 : params.projection.y / over;
}

vec3 placeAt(vec2 gs, float w) {
    return vec3((gs - params.centre.xy) * w / params.projection.zw, w);
}
vec3 place(vec2 gs) { return placeAt(gs, distanceAt(gs)); }

// The normal of the triangle drawn at `gs` in the view (surface_logic.h), when the surface pass
// has one there.
bool surfaceNormal(vec2 gs, out vec3 normal) {
    vec4 s = texelFetch(surface, ivec2(clamp(gs, params.bounds.xy + 0.5, params.bounds.zw - 0.5) * params.sizes.y), 0);
    if ((uint(s.a * 255.0 + 0.5) & 1u) == 0u)
        return false;
    vec2 e = s.xy * 2.0 - 1.0;
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0)
        n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    n = normalize(n);
    normal = normalize(vec3(dot(n, params.axes[0].xyz), dot(n, params.axes[1].xyz), dot(n, params.axes[2].xyz)));
    return true;
}

// What the game has faded out before the camera, but whose depth is here (surface_logic.h faint).
bool faintAt(vec2 gs) {
    if (params.surfaceOn.x < 0.5)
        return false;
    vec4 s = texelFetch(surface, ivec2(clamp(gs, params.bounds.xy + 0.5, params.bounds.zw - 0.5) * params.sizes.y), 0);
    return (uint(s.a * 255.0 + 0.5) & 8u) != 0u;
}

// Our own blades of grass (material_logic.h kKindBlade): thin and moving, what they hide of each
// other changes from frame to frame; their own colour has the dark at the root.
bool bladeAt(vec2 gs) {
    if (params.surfaceOn.x < 0.5)
        return false;
    vec4 s = texelFetch(surface, ivec2(clamp(gs, params.bounds.xy + 0.5, params.bounds.zw - 0.5) * params.sizes.y), 0);
    return ((uint(s.a * 255.0 + 0.5) >> 4u) & 15u) == 6u;
}

vec4 packed(float open, float w) {
    float d = clamp(w / DEPTH_RANGE, 0.0, 1.0) * 255.0;
    return vec4(open, floor(d) / 255.0, fract(d), 1.0);
}
float unpacked(vec4 c) { return (round(c.g * 255.0) + c.b) / 255.0 * DEPTH_RANGE; }

// How much of what stands at `far` (gs, distance wf) closes in the point at `gs` (distance w)
// rather than merely being in front of it. A corner's walls meet, so the depth goes from one
// to the other bit by bit; a person before a wall has a gap behind, where it jumps at once, and
// shading the wall for that drew a dark smudge round them (Dah 2026-12-18). The steepest
// stretch of the way is halved down to an eighth: all of the difference still in it, a jump.
float joined(vec2 gs, float w, vec2 far, float wf) {
    float whole = abs(wf - w);
    if (whole < 1.0 + w * 0.004)
        return 1.0;
    vec2 a = gs, b = far;
    float wa = w, wb = wf;
    for (int i = 0; i < 3; ++i) {
        vec2 m = 0.5 * (a + b);
        float wm = distanceAt(m);
        if (abs(wm - wa) > abs(wb - wm)) {
            b = m;
            wb = wm;
        } else {
            a = m;
            wa = wm;
        }
    }
    return 1.0 - smoothstep(0.45, 0.8, abs(wb - wa) / whole);
}

void main() {
    if (params.centre.w > 0.5) {
        ivec2 at = ivec2(gl_FragCoord.xy), last = textureSize(source, 0) - 1;
        vec4 here = texelFetch(source, at, 0);
        float w = unpacked(here), sum = 0.0, total = 0.0;
        for (int y = -2; y < 2; ++y)
            for (int x = -2; x < 2; ++x) {
                vec4 c = texelFetch(source, clamp(at + ivec2(x, y), ivec2(0), last), 0);
                float weight = max(0.0, 1.0 - abs(unpacked(c) - w) / (2.0 + w * 0.02)) + 1.0e-4;
                sum += c.r * weight;
                total += weight;
            }
        outColor = vec4(sum / total, here.gb, 1.0);
        return;
    }

    vec2 gs = gl_FragCoord.xy * params.sizes.x;
    float w = distanceAt(gs);
    if (w > FADE_TO || faintAt(gs) || bladeAt(gs)) {
        outColor = packed(1.0, w);
        return;
    }
    vec3 p = placeAt(gs, w);
    // The surface's way, from the nearer neighbour on each axis, so an edge keeps its own.
    float e = max(params.sizes.x, 1.0 / params.sizes.y);
    vec3 l = p - place(gs - vec2(e, 0.0)), r = place(gs + vec2(e, 0.0)) - p;
    vec3 u = p - place(gs - vec2(0.0, e)), d = place(gs + vec2(0.0, e)) - p;
    vec3 across = abs(l.z) < abs(r.z) ? l : r, down = abs(u.z) < abs(d.z) ? u : d;
    vec3 normal = normalize(cross(down, across));
    if (dot(normal, p) > 0.0)
        normal = -normal;
    vec3 own;
    if (params.surfaceOn.x > 0.5 && surfaceNormal(gs, own))
        normal = dot(own, p) > 0.0 ? -own : own;

    int count = int(params.sizes.z);
    vec2 reach = min(RADIUS * params.projection.zw / w, vec2(70.0));
    ivec2 cell = ivec2(gl_FragCoord.xy) & 3;
    float turn = float((cell.x * 5 + cell.y * 3 + (cell.x ^ cell.y) * 7) & 15) / 16.0;
    float bias = 0.35 + w * 0.003, closed = 0.0;
    for (int i = 0; i < count; ++i) {
        float along = (float(i) + 0.5 + turn * 0.5) / (float(count) + 0.5);
        float angle = 6.2831853 * (turn + float(i) * 0.38196601);
        vec2 far = gs + vec2(cos(angle), sin(angle)) * reach * along;
        vec3 v = place(far) - p;
        float apart = dot(v, v), near = max(RADIUS * RADIUS - apart, 0.0) / (RADIUS * RADIUS);
        float here = near * near * near * max((dot(v, normal) - bias) * RADIUS / (apart + 4.0), 0.0);
        if (here > 0.0)
            closed += here * joined(gs, w, far, p.z + v.z);
    }
    float open = clamp(1.0 - params.sizes.w * closed / float(count), 0.5, 1.0);
    // Once more, softer, over some 3 m: rooms, arches and what stands close together (High).
    if (params.surfaceOn.z > 0.0) {
        vec2 wide = min(WIDE * params.projection.zw / w, vec2(150.0));
        float shut = 0.0, slack = 2.0 + w * 0.006;
        for (int i = 0; i < 4; ++i) {
            float along = (float(i) + 0.6 + turn * 0.8) / 5.0;
            float angle = 6.2831853 * (turn + 0.37 + float(i) * 0.38196601);
            vec2 far = gs + vec2(cos(angle), sin(angle)) * wide * sqrt(along);
            vec3 v = place(far) - p;
            float size = length(v), near = clamp(1.0 - size / WIDE, 0.0, 1.0);
            float here = near * max((dot(v, normal) - slack) / (size + 1.0), 0.0);
            if (here > 0.0)
                shut += here * joined(gs, w, far, p.z + v.z);
        }
        open *= max(1.0 - params.surfaceOn.z * shut / 4.0, 0.55);
    }
    outColor = packed(mix(open, 1.0, smoothstep(FADE_FROM, FADE_TO, w)), w);
}
