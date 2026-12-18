#version 450

// Light the game leaves out, found from the finished scene's colours and depth (Rogue Galaxy:
// added). Pass 0, for each point: whether something close by stands between it and the sun, the
// small shadows under feet, steps and stones that the game's own (people only, on the ground)
// do not have; and the light the surfaces around it throw back on it, in their colour. Pass 1
// averages both over the 4x4 of the sampling pattern, but not across a step in depth.
//
// Out: rgb the light thrown back (over BOUNCE_RANGE), a how much of the sun reaches it.
layout(set = 2, binding = 0) uniform sampler2D source; // pass 0: the scene, linear; 1: pass 0's
layout(set = 2, binding = 1) uniform sampler2D depth;
layout(set = 3, binding = 0) uniform SceneParams {
    vec4 projection; // as in scene_ao.frag
    vec4 centre;     // z: the depth's highest; w: the pass
    vec4 sizes;      // GS pixels a pixel here covers, the depth's pixels to a GS pixel, 1 shadows, 1 light
    vec4 bounds;     // GS pixels
    vec4 sun;        // the way to it, in the view (right, down, ahead); w: 0 for none
} params;
layout(location = 0) out vec4 outColor;

const float BOUNCE_RANGE = 0.5;
const float REACH = 70.0;       // of the light thrown back: 3.5 m
const float SHADOW_REACH = 26.0; // 1.3 m
const float FADE_FROM = 1200.0, FADE_TO = 2200.0;

float distanceAt(vec2 gs) {
    gs = clamp(gs, params.bounds.xy + 0.5, params.bounds.zw - 0.5);
    float z = texelFetch(depth, ivec2(gs * params.sizes.y), 0).r * params.centre.z;
    float over = z - params.projection.x;
    return z < 1.0 || over * params.projection.y <= 0.0 ? 1.0e6 : params.projection.y / over;
}
vec3 placeAt(vec2 gs, float w) { return vec3((gs - params.centre.xy) * w / params.projection.zw, w); }
vec3 place(vec2 gs) { return placeAt(gs, distanceAt(gs)); }
vec2 seen(vec3 p) { return p.xy * params.projection.zw / p.z + params.centre.xy; }
bool inside(vec2 gs) { return all(greaterThan(gs, params.bounds.xy)) && all(lessThan(gs, params.bounds.zw)); }

void main() {
    vec2 gs = gl_FragCoord.xy * params.sizes.x;
    float w = distanceAt(gs);
    if (params.centre.w > 0.5) {
        ivec2 at = ivec2(gl_FragCoord.xy), last = textureSize(source, 0) - 1;
        vec4 sum = vec4(0.0);
        float total = 0.0;
        for (int y = -2; y < 2; ++y)
            for (int x = -2; x < 2; ++x) {
                ivec2 o = clamp(at + ivec2(x, y), ivec2(0), last);
                float there = distanceAt((vec2(o) + 0.5) * params.sizes.x);
                float weight = max(0.0, 1.0 - abs(there - w) / (2.0 + w * 0.02)) + 1.0e-4;
                sum += texelFetch(source, o, 0) * weight;
                total += weight;
            }
        outColor = sum / total;
        return;
    }
    outColor = vec4(0.0, 0.0, 0.0, 1.0);
    if (w > FADE_TO)
        return;
    float fade = 1.0 - smoothstep(FADE_FROM, FADE_TO, w);
    vec3 p = placeAt(gs, w);
    float e = max(params.sizes.x, 1.0 / params.sizes.y);
    vec3 l = p - place(gs - vec2(e, 0.0)), r = place(gs + vec2(e, 0.0)) - p;
    vec3 u = p - place(gs - vec2(0.0, e)), d = place(gs + vec2(0.0, e)) - p;
    vec3 across = abs(l.z) < abs(r.z) ? l : r, down = abs(u.z) < abs(d.z) ? u : d;
    vec3 normal = normalize(cross(down, across));
    if (dot(normal, p) > 0.0)
        normal = -normal;
    ivec2 cell = ivec2(gl_FragCoord.xy) & 3;
    float turn = float((cell.x * 5 + cell.y * 3 + (cell.x ^ cell.y) * 7) & 15) / 16.0;

    float facing = dot(normal, params.sun.xyz);
    if (params.sizes.z > 0.5 && params.sun.w > 0.5 && facing > 0.08) {
        // From a little off the surface, or it would shade itself.
        vec3 from = p + normal * (0.5 + w * 0.004);
        const int steps = 14;
        float behind = 0.0;
        for (int i = 0; i < steps; ++i) {
            float along = (float(i) + 0.3 + turn * 0.7) / float(steps);
            along *= along;
            vec3 at = from + params.sun.xyz * (SHADOW_REACH * along);
            vec2 on = seen(at);
            if (at.z < 5.0 || !inside(on))
                break;
            // In front of the way to the sun, but not so far that it only looks to be in it.
            float before = at.z - distanceAt(on);
            if (before > 0.25 + w * 0.002 && before < 3.0 + 10.0 * along) {
                behind = 1.0 - smoothstep(0.5, 1.0, along);
                break;
            }
        }
        // Only on what is flat for 40 cm around, the ground and walls: on people's clothes and
        // skin these made grey blots. Along a flat surface 1 / distance goes evenly over the
        // picture, so two steps along it change it twice as much as one.
        if (behind > 0.0) {
            vec2 around = clamp(4.0 * params.projection.zw / w, vec2(e * 2.0), vec2(40.0));
            float level = 0.0;
            for (int i = 0; i < 8; ++i) {
                float angle = 0.3927 + 0.7854 * float(i);
                vec2 o = vec2(cos(angle), sin(angle)) * around;
                float bent = 1.0 / w - 2.0 / distanceAt(gs + o) + 1.0 / distanceAt(gs + 2.0 * o);
                level += abs(bent) * w * w < 0.35 + w * 0.0015 ? 1.0 : 0.0;
            }
            behind *= smoothstep(2.0, 4.5, level);
        }
        outColor.a = 1.0 - behind * smoothstep(0.08, 0.35, facing) * fade;
    }

    if (params.sizes.w > 0.5) {
        const int count = 10;
        vec2 reach = min(REACH * params.projection.zw / w, vec2(140.0));
        vec3 sum = vec3(0.0);
        for (int i = 0; i < count; ++i) {
            float along = sqrt((float(i) + 0.5 + turn * 0.5) / (float(count) + 0.5));
            float angle = 6.2831853 * (turn + float(i) * 0.38196601);
            vec2 on = gs + vec2(cos(angle), sin(angle)) * reach * along;
            if (!inside(on))
                continue;
            vec3 v = place(on) - p;
            float apart = dot(v, v);
            float near = max(1.0 - apart / (REACH * REACH), 0.0);
            float toward = max(dot(v, normal) / sqrt(apart + 1.0) - 0.1, 0.0);
            if (near * toward > 0.0) {
                vec3 c = textureLod(source, on * params.sizes.y / vec2(textureSize(source, 0)), 0.0).rgb;
                sum += c * c * near * toward;
            }
        }
        outColor.rgb = clamp(sum * (4.0 / float(count)) * fade / BOUNCE_RANGE, 0.0, 1.0);
    }
}
