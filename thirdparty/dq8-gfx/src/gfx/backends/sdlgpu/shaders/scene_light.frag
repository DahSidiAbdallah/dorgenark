#version 450

// Light the game leaves out, found from the finished scene's colours and depth (Rogue Galaxy:
// added). Pass 0, for each point: the light the surfaces around it throw back on it, in their
// colour, and how far the sun's shadow may lie on it. Pass 1 averages what a pass found over
// the 4x4 of the sampling pattern, but not across a step in depth. Pass 2, for each way one
// looks: how much sunlit air lies along it, so that what stands before the sun leaves shafts.
//
// Out: 0, rgb the light thrown back (over BOUNCE_RANGE), a the shadow's room; 2, r the shafts.
// The first pixel of 0 (and of 1, its copy) is for scene_finish.frag: r and g how much of what
// is seen the sun reaches (r + g / 255, eased over a few frames), a how much of the picture is
// blown out to white.
layout(set = 2, binding = 0) uniform sampler2D source; // pass 0: the scene, linear; 1: pass 0's
layout(set = 2, binding = 1) uniform sampler2D depth;
layout(set = 2, binding = 2) uniform sampler2D history; // pass 0: pass 1's picture of the frame before
layout(set = 2, binding = 3) uniform sampler2D surface; // pass 0: native_meshes.cpp drawSurface's, with surfaceOn
layout(set = 2, binding = 4) uniform sampler2DShadow sunMap; // passes 0 and 2: native_meshes.cpp drawSun
layout(set = 3, binding = 0) uniform SceneParams {
    vec4 projection; // as in scene_ao.frag
    vec4 centre;     // z: the depth's highest; w: the pass
    vec4 sizes;      // GS pixels a pixel here covers, the depth's pixels to a GS pixel, 1 shadows, 1 light
    vec4 bounds;     // GS pixels
    vec4 sun;        // the way to it, in the view (right, down, ahead), for pass 2 in the world; w: 0 for none
    vec4 ways[3];    // pass 0: in a story scene, how far up each of the view's axes leads, ways[0].w Effects Strength (1 to 2) with shadows; pass 2: the view's right, down and ahead in the world; w: where it looks from
    vec4 sunAxes[3]; // the sun's map: across, down, depth; for pass 0 by the view's axes, w from where it looks
    vec4 sunBoxes[2];
    vec4 axes[3];    // the view's right, down and ahead in the world (for the surface's normals)
    vec4 surfaceOn;  // x: 1 with the surface pass's picture; 0: the normals from the depth, as before; y: the depth's pixels to a GS pixel, when it is scene_depth.frag's
} params;
layout(location = 0) out vec4 outColor;

const float BOUNCE_RANGE = 0.5;
const float REACH = 70.0;       // of the light thrown back: 3.5 m
const float SHAFT_REACH = 1900.0;
const float FADE_FROM = 1200.0, FADE_TO = 2200.0;

float distanceAt(vec2 gs) {
    gs = clamp(gs, params.bounds.xy + 0.5, params.bounds.zw - 0.5);
    float z = texelFetch(depth, ivec2(gs * (params.surfaceOn.y > 0.0 ? params.surfaceOn.y : params.sizes.y)), 0).r * params.centre.z;
    float over = z - params.projection.x;
    return z < 1.0 || over * params.projection.y <= 0.0 ? 1.0e6 : params.projection.y / over;
}
vec3 placeAt(vec2 gs, float w) { return vec3((gs - params.centre.xy) * w / params.projection.zw, w); }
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
vec3 place(vec2 gs) { return placeAt(gs, distanceAt(gs)); }
vec2 seen(vec3 p) { return p.xy * params.projection.zw / p.z + params.centre.xy; }
bool inside(vec2 gs) { return all(greaterThan(gs, params.bounds.xy)) && all(lessThan(gs, params.bounds.zw)); }

// Whether the sun reaches a place in the world: the fine box of its map, then the wide one.
float sunReaches(vec3 at) {
    vec2 on = vec2(dot(params.sunAxes[0].xyz, at), dot(params.sunAxes[1].xyz, at));
    float far = dot(params.sunAxes[2].xyz, at) + params.sunAxes[2].w;
    for (int box = 0; box < 2; ++box) {
        vec2 c = (on - params.sunBoxes[box].xy) * params.sunBoxes[box].z;
        if (max(abs(c.x), abs(c.y)) < 0.98)
            return textureLod(sunMap, vec3((c.x * 0.5 + 0.5 + float(box)) * 0.5, c.y * 0.5 + 0.5, far - 0.0005), 0.0);
    }
    return 1.0;
}

// How much of the picture is blown out to white: a scene in a white haze, a fade, a flash.
float blownOut() {
    float white = 0.0;
    for (int y = 0; y < 14; ++y)
        for (int x = 0; x < 16; ++x) {
            vec2 on = mix(params.bounds.xy, params.bounds.zw, (vec2(x, y) + 0.5) / vec2(16.0, 14.0));
            vec3 c = textureLod(source, on * params.sizes.y / vec2(textureSize(source, 0)), 0.0).rgb;
            white += min(c.r, min(c.g, c.b)) > 0.92 ? 1.0 : 0.0;
        }
    return white / 224.0;
}

// How much of what is seen within the shadows' reach the sun reaches, from 0 to 1 (1 with no
// shadows, or too little seen to tell). A room under a roof the map has, however high, or a
// maze between walls the sun never looks down: nearly nothing. Its shadow on everything there
// would only darken the room, and scene_finish.frag leaves it out.
// Pass 0, with shadows: whether the sun reaches a place seen (by the view's axes), 0 to 1;
// -1 off the sun's map.
float sunReachesSeen(vec3 v) {
    vec2 on = vec2(dot(params.sunAxes[0].xyz, v), dot(params.sunAxes[1].xyz, v)) + vec2(params.sunAxes[0].w, params.sunAxes[1].w);
    float far = dot(params.sunAxes[2].xyz, v) + params.sunAxes[2].w - 3.0 * length(params.sunAxes[2].xyz);
    for (int box = 0; box < 2; ++box) {
        vec2 c = (on - params.sunBoxes[box].xy) * params.sunBoxes[box].z;
        if (max(abs(c.x), abs(c.y)) < 0.98)
            return textureLod(sunMap, vec3((c.x * 0.5 + 0.5 + float(box)) * 0.5, c.y * 0.5 + 0.5, far), 0.0);
    }
    return -1.0;
}

// What the game has faded out before the camera, but whose depth is here (surface_logic.h faint).
bool faintAt(vec2 gs) {
    if (params.surfaceOn.x < 0.5)
        return false;
    vec4 s = texelFetch(surface, ivec2(clamp(gs, params.bounds.xy + 0.5, params.bounds.zw - 0.5) * params.sizes.y), 0);
    return (uint(s.a * 255.0 + 0.5) & 8u) != 0u;
}

float sunSeen() {
    if (params.sizes.z < 0.5 || params.sun.w < 0.5)
        return 1.0;
    float lit = 0.0, all = 0.0;
    for (int y = 0; y < 14; ++y)
        for (int x = 0; x < 16; ++x) {
            vec2 gs = mix(params.bounds.xy, params.bounds.zw, (vec2(x, y) + 0.5) / vec2(16.0, 14.0));
            float w = distanceAt(gs);
            if (w > FADE_TO)
                continue;
            float reaches = sunReachesSeen(placeAt(gs, w));
            if (reaches >= 0.0) {
                lit += reaches;
                all += 1.0;
            }
        }
    return all < 8.0 ? 1.0 : lit / all;
}

void main() {
    // The first pixel of passes 0 and 1 carries it to scene_finish.frag.
    if (params.centre.w < 1.5 && all(lessThan(gl_FragCoord.xy, vec2(1.0)))) {
        if (params.centre.w > 0.5) {
            outColor = texelFetch(source, ivec2(0), 0);
            return;
        }
        // Eased from the frame before: a room the sun's map has a roof over now and then, or a
        // view that turns past a sunlit doorway, made the shadows blink on and off (Dah
        // 2026-12-19, closed dungeons). About a third of a second to follow a change.
        vec4 before = texelFetch(history, ivec2(0), 0);
        float was = clamp(before.r + before.g / 255.0, 0.0, 1.0), now = sunSeen();
        float seen = now >= 1.0 ? 1.0 : mix(was, now, 0.06);
        float high = floor(seen * 255.0) / 255.0;
        outColor = vec4(high, (seen - high) * 255.0, 0.0, blownOut());
        return;
    }
    vec2 gs = gl_FragCoord.xy * params.sizes.x;
    float w = distanceAt(gs);
    if (params.centre.w > 1.5) {
        vec3 v = vec3((gs - params.centre.xy) / params.projection.zw, 1.0);
        vec3 way = params.ways[0].xyz * v.x + params.ways[1].xyz * v.y + params.ways[2].xyz * v.z;
        vec3 eye = vec3(params.ways[0].w, params.ways[1].w, params.ways[2].w);
        float reach = min(w, SHAFT_REACH), lit = 0.0, all = 0.0;
        ivec2 c = ivec2(gl_FragCoord.xy) & 3;
        float off = (float((c.x * 5 + c.y * 3 + (c.x ^ c.y) * 7) & 15) + 0.5) / 16.0;
        const int steps = 24;
        for (int i = 0; i < steps; ++i) {
            float along = reach * (float(i) + off) / float(steps);
            float share = exp(-along / 1400.0);
            lit += share * sunReaches(eye + way * along);
            all += 1.0;
        }
        float toward = max(dot(normalize(way), params.sun.xyz), 0.0);
        outColor = vec4(vec3(lit / all * (reach / SHAFT_REACH) * (0.03 + 0.97 * toward * toward)), 1.0);
        return;
    }
    if (params.centre.w > 0.5) {
        ivec2 at = ivec2(gl_FragCoord.xy), last = textureSize(source, 0) - 1;
        vec4 sum = vec4(0.0);
        float total = 0.0;
        for (int y = -2; y < 2; ++y)
            for (int x = -2; x < 2; ++x) {
                ivec2 o = clamp(at + ivec2(x, y), ivec2(0), last);
                o.x += o == ivec2(0) ? 1 : 0; // the first pixel carries no light, but the sun's share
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
    if (faintAt(gs)) {
        outColor.a = 0.0; // no shadow and no light of its own either
        return;
    }
    float fade = 1.0 - smoothstep(FADE_FROM, FADE_TO, w);
    vec3 p = placeAt(gs, w);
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
    ivec2 cell = ivec2(gl_FragCoord.xy) & 3;
    float turn = float((cell.x * 5 + cell.y * 3 + (cell.x ^ cell.y) * 7) & 15) / 16.0;

    // How far the sun's shadow (scene_finish.frag's) may lie here: not on what faces away from
    // the sun. Where it is flat for 40 cm around, the ground and walls, up to 1; on people's
    // clothes and steps less than half, which asks for more room between it and what shades it.
    if (params.sizes.z > 0.5 && params.sun.w > 0.5) {
        float facing = smoothstep(0.05, 0.30, dot(normal, params.sun.xyz));
        vec2 around = clamp(4.0 * params.projection.zw / w, vec2(e * 2.0), vec2(160.0)); // a face close up is 40 cm wide and more, and not flat
        float level = 0.0;
        // Along a flat surface 1 / distance goes evenly over the picture, so two steps along
        // it change it twice as much as one.
        for (int i = 0; i < 8 && facing > 0.0; ++i) {
            float angle = 0.3927 + 0.7854 * float(i);
            vec2 o = vec2(cos(angle), sin(angle)) * around;
            float bent = 1.0 / w - 2.0 / distanceAt(gs + o) + 1.0 / distanceAt(gs + 2.0 * o);
            level += abs(bent) * w * w < 0.35 + w * 0.0015 ? 1.0 : 0.0;
        }
        float flatness = smoothstep(2.0, 4.5, level);
        // A face close up is as flat as a wall: in a scene only the ground is sure to be neither.
        if (dot(params.ways[0].xyz, params.ways[0].xyz) > 0.5)
            flatness *= smoothstep(0.80, 0.95, abs(dot(normal, params.ways[0].xyz)));
        outColor.a = facing * mix(0.45, 1.0, flatness);
    }

    if (params.sizes.w > 0.5) {
        const int count = 10;
        vec2 reach = min(REACH * params.projection.zw / w, vec2(140.0));
        vec3 sum = vec3(0.0);
        // Past Natural, with the sun's shadows, what throws light throws more of it where the
        // sun is on it and less in its shadow: the sunlit ground colours what stands by it,
        // ground in shade hardly does. As much in all when half of it is sunlit.
        float sunWeighs = params.sizes.z > 0.5 && params.sun.w > 0.5 ? clamp(params.ways[0].w - 1.0, 0.0, 1.0) : 0.0;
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
            // What stands between this point and the eye shows the eye its front, which faces
            // away from here: its colour is not what it throws this way. Without this, someone
            // before a wall lit the wall about him in his own colours, a ghostly glow (Dah
            // 2026-12-19, Jaster by a wall). Beside it or beyond it, as the ground under a wall,
            // it still throws its light.
            toward *= 1.0 - smoothstep(0.3, 0.7, dot(v, -normalize(p)) / sqrt(apart + 1.0));
            if (near * toward > 0.0) {
                vec3 c = textureLod(source, on * params.sizes.y / vec2(textureSize(source, 0)), 0.0).rgb;
                float weight = 1.0;
                if (sunWeighs > 0.0) {
                    float reaches = sunReachesSeen(p + v);
                    if (reaches >= 0.0)
                        weight = mix(1.0, 0.35 + 1.3 * reaches, sunWeighs);
                }
                sum += c * c * near * toward * weight;
            }
        }
        outColor.rgb = clamp(sum * (4.0 / float(count)) * fade / BOUNCE_RANGE, 0.0, 1.0);
    }
}
