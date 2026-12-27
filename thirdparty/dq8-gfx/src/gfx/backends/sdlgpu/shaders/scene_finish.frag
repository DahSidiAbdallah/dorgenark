#version 450

// The scene's last pass, before the game draws its menus and hints over it (Rogue Galaxy:
// added): edges smoothed as FXAA does (after Timothy Lottes's console version), and times
// the ambient occlusion (scene_ao.frag). Without the smoothing the pass only gives the
// factor, and its blending multiplies the frame by it.
layout(set = 2, binding = 0) uniform sampler2D frame; // a copy of it, linear
layout(set = 2, binding = 1) uniform sampler2D occlusion;
layout(set = 2, binding = 2) uniform sampler2D depth;
layout(set = 2, binding = 3) uniform sampler2D light; // scene_light.frag's
layout(set = 2, binding = 4) uniform sampler2D shafts; // its pass 2's
layout(set = 2, binding = 5) uniform sampler2D shine; // how much a pixel mirrors: native_meshes.cpp drawShine
layout(set = 2, binding = 6) uniform sampler2D surface; // native_meshes.cpp drawSurface, with surfaceOn
layout(set = 2, binding = 7) uniform sampler2D mirror; // native_meshes.cpp drawMirror, with mirrorAt
layout(set = 2, binding = 8) uniform sampler2D roofs; // place_logic.h RoofMap, with mirrorAt.w
layout(set = 2, binding = 9) uniform sampler2D detail; // Surface Detail (detail_logic.h), with roofAt.w
layout(set = 2, binding = 10) uniform sampler2DShadow sunMap; // native_meshes.cpp drawSun
layout(set = 3, binding = 0) uniform SceneParams {
    vec4 projection; // as in scene_ao.frag
    vec4 centre;     // w: sharpening + 100 * scale
    vec4 sizes;      // x: occlusion pixels to a frame pixel; y: 2 smoothing, 1 the copy as it is, 0 the occlusion alone multiplied; z: occlusion, w: the occlusion alone (0 or 1)
    vec4 bounds;     // in the frame's pixels
    vec4 extras;     // frame pixels to a GS pixel, waters, 1 with shadows, 1 with light
    vec4 ways[3];    // the view's right, down and ahead in the world; w: where it looks from
    vec4 clock;      // x: seconds, y: the light pass's pixels to a frame pixel, z: the shafts', 0 without; w: the effects view (sdlgpu_window.h EffectsView), 0 none
    vec4 waters[8];  // x0, z0, x1, z1 in the world
    vec4 levels[2];  // their heights
    vec4 sunAxes[3]; // the sun's map: across, down, depth, in the world
    vec4 sunBoxes[2]; // the fine box and the wide: centre, 1 / half its width
    vec4 last;       // x: 1 with the light pass, 2 when sunLeft() does not go by it, y: how much sun there is, z: 1 with `shine`, 2 to show it alone; w: 1 in a story scene
    vec4 strength;   // x: Effects Strength, 1 Natural, 1.5 Rich, 2 Bold; yzw: the way to the sun in the world, 0 for none
    vec4 surfaceOn;  // x: 1 with the surface pass's picture; 0: the normals from the depth, as before
    vec4 fog;        // rgb: the game's fog colour; w: 1 to take its fog out before the effects (plan step 3)
    vec4 sunLight;   // rgb: the game's sun colour on its characters (plan step 4), in the VU's units
    vec4 ambientLight; // rgb: its ambient, the same units; w: 1 to take the shadow's depth from them
    vec4 mirrorAt;   // x: 1 with the water's mirror; y: the level it is of; z: waters that take a fainter shadow; w: the sun's share under the open sky
    vec4 roofAt;     // xy: the spot the roof map is about; z: 1 when only water tells the waves over a reflection; w: 1 with `detail`
    // The new look (Rogue Galaxy: added). All of it needs the surface pass, which has what a thing
    // is made of (material_logic.h) over its four flags.
    vec4 look;       // x: the water's level, 0 as before; y: how much the place's metal mirrors; z: fires; w: how far clouds show
    vec4 water;      // x: how much finer waves break it; y: the sun's glints; z: the shore's light line; w: 1 when it mirrors
    vec4 clouds;     // xy: how far they have drifted, in their cells; z: how dark their shadows are
    vec4 fires[4];   // where; w: how far its light goes
    vec4 fireLit;    // how bright each is now
    vec4 fireLook;   // x: their light on people; y: the shadows people throw in the glow; z: how many people; w: 1 where metal mirrors two ways, as rough as it is
    vec4 people[8];  // x, z, the feet, how wide
    // The living world (living_logic.h; sdlgpu_backend.cpp placeMood).
    vec4 fireColours[4]; // rgb: each one's light; w: 0 a fire, 1 a lamp, 2 a wisp
    vec4 mist;       // x: how thick; y: the floor it lies on; z: how high; w: how far it has drifted, in cells
    vec4 mistColour; // rgb
    vec4 tint;       // rgb: what the place's light is times; w: 1 with the living world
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

float distanceOf(vec2 p) {
    p = clamp(p, params.bounds.xy + 0.5, params.bounds.zw - 0.5);
    float z = texelFetch(depth, ivec2(p), 0).r * params.centre.z, over = z - params.projection.x;
    return z < 1.0 || over * params.projection.y <= 0.0 ? 1.0e6 : params.projection.y / over;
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

// A pass of the light's, put back to full size as the occlusion is.
vec4 lightAt(sampler2D light, float by, vec2 p) {
    float w = distanceOf(p);
    if (w > 1.0e5)
        return textureLod(light, p * by / vec2(textureSize(light, 0)), 0.0);
    float frameOf = 1.0 / by;
    vec2 q = p * by - 0.5;
    ivec2 base = ivec2(floor(q)), last = textureSize(light, 0) - 1;
    vec2 f = q - vec2(base);
    vec4 sum = vec4(0.0);
    float total = 0.0;
    for (int i = 0; i < 4; ++i) {
        ivec2 o = ivec2(i & 1, i >> 1), at = clamp(base + o, ivec2(0), last);
        at.x += at == ivec2(0) ? 1 : 0; // the light's first pixel holds what is not light
        vec2 s = mix(1.0 - f, f, vec2(o));
        float there = distanceOf((vec2(at) + 0.5) * frameOf);
        float weight = (s.x * s.y + 1.0e-3) / (0.05 + abs(there - w) / (1.0 + w * 0.01));
        sum += texelFetch(light, at, 0) * weight;
        total += weight;
    }
    return sum / total;
}

// The sun's shadow on somebody: what stands in it as a whole, from 16 spots about half a metre
// round, and nothing they throw on themselves. A leaf's or a branch's shadow is as small as a face
// and lay on it as dark patches with hard edges (Dah 2026-12-26).
const float kPersonSoft = 10.0, kPersonApart = 30.0;
float shadedPerson(vec2 uv, float far, float reach) {
    float lit = 0.0;
    for (int i = 0; i < 16; ++i) {
        float a = float(i) * 2.399963, k = sqrt((float(i) + 0.5) / 16.0) * reach;
        lit += textureLod(sunMap, vec3(uv + vec2(cos(a) * 0.5, sin(a)) * k, far), 0.0);
    }
    return lit / 16.0;
}

uint kindAt(vec2 p);
bool smoothWay(vec2 p, out vec3 n);
// The sun's shadow at a pixel: 1 all of it. `room`: scene_light.frag's.
float shaded(vec2 p, float room) {
    float w = distanceOf(p);
    if (w > 3400.0 || room < 0.02)
        return 0.0;
    vec3 v = vec3((p / params.extras.x - params.centre.xy) / params.projection.zw, 1.0) * w;
    vec3 at = vec3(params.ways[0].w, params.ways[1].w, params.ways[2].w) + params.ways[0].xyz * v.x +
              params.ways[1].xyz * v.y + params.ways[2].xyz * v.z;
    vec2 on = vec2(dot(params.sunAxes[0].xyz, at), dot(params.sunAxes[1].xyz, at));
    vec2 size = vec2(textureSize(sunMap, 0));
    float lit = 1.0;
    bool person = kindAt(p) == 7u;
    for (int box = 0; box < 2; ++box) {
        vec2 c = (on - params.sunBoxes[box].xy) * params.sunBoxes[box].z;
        if (max(abs(c.x), abs(c.y)) > 0.98)
            continue;
        // Nearer the sun by this much is something else and not the surface itself. In a story
        // scene what is not flat takes none from within 3 m: a hood on its own face, one person on another.
        // The surface's own allowance grows with the texel: 0.9 and 3.0 at the boxes of 34 m and
        // 200 m, as much more as a wider box's texel is.
        float texel = 2.0 / (params.sunBoxes[box].z * float(size.y));
        float own = texel * (box == 0 ? 0.9 / 0.33203 : 3.0 / 1.95313);
        float apart = mix(params.last.w > 0.5 ? 60.0 : 9.0, own, smoothstep(0.45, 0.85, room)) + w * 0.0008;
        apart = person ? max(apart, kPersonApart) : apart;
        float far = dot(params.sunAxes[2].xyz, at) + params.sunAxes[2].w - apart * length(params.sunAxes[2].xyz);
        vec2 uv = vec2((c.x * 0.5 + 0.5 + float(box)) * 0.5, c.y * 0.5 + 0.5);
        if (person) {
            // (The map holds its two boxes side by side, so across a spot is half as far as down.)
            lit = shadedPerson(uv, far, kPersonSoft * params.sunBoxes[box].z * 0.5);
            break;
        }
        // The corners first: all alike, nearly every pixel, the rest would say the same.
        vec2 o = 1.1 / size;
        float corners = textureLod(sunMap, vec3(uv - o, far), 0.0) + textureLod(sunMap, vec3(uv + o, far), 0.0) +
                        textureLod(sunMap, vec3(uv + vec2(o.x, -o.y), far), 0.0) + textureLod(sunMap, vec3(uv + vec2(-o.x, o.y), far), 0.0);
        if (corners <= 0.0 || corners >= 4.0) {
            lit = corners * 0.25;
            break;
        }
        lit = corners + 4.0 * textureLod(sunMap, vec3(uv, far), 0.0) +
              2.0 * (textureLod(sunMap, vec3(uv - vec2(o.x, 0.0), far), 0.0) + textureLod(sunMap, vec3(uv + vec2(o.x, 0.0), far), 0.0) +
                     textureLod(sunMap, vec3(uv - vec2(0.0, o.y), far), 0.0) + textureLod(sunMap, vec3(uv + vec2(0.0, o.y), far), 0.0));
        lit /= 16.0;
        break;
    }
    return (1.0 - lit) * smoothstep(0.02, 0.40, room) * (1.0 - smoothstep(2200.0, 3400.0, w));
}

// How much of the sun's shadow to lay at all: none where the sun reaches almost nothing that is
// seen (scene_light.frag's sunSeen, in its first pixel), as under a roof the test of
// scene_surfaces.cpp missed (a hall higher than 32 m, a maze open to a sky the sun never looks
// down into): there the shadow lies over everything and only darkens the room. From 2% of what
// is seen in sunlight it comes in, whole from 10%.
float sunLeft() {
    // last.x 2: the place's own roofs are known, and the picture is not asked: what it shows
    // changes with every turn of the camera (effects_screen_gate).
    if (params.extras.z < 0.5 || params.last.x < 0.5 || params.last.x > 1.5)
        return params.last.y;
    vec4 first = texelFetch(light, ivec2(0), 0);
    return params.last.y * smoothstep(0.02, 0.10, first.r + first.g / 255.0);
}

// How far a pixel lies under the open sky, by what the roof map has over its spot: with the party
// under a roof, what is seen out of the door is not. 0 where nothing is known.
bool surfaceNormal(vec2 p, out vec3 normal);
float underSky(vec2 p) {
    float w = distanceOf(p);
    if (w > 1.0e5)
        return 1.0;
    vec3 v = vec3((p / params.extras.x - params.centre.xy) / params.projection.zw, 1.0) * w;
    vec3 at = vec3(params.ways[0].w, params.ways[1].w, params.ways[2].w) + params.ways[0].xyz * v.x +
              params.ways[1].xyz * v.y + params.ways[2].xyz * v.z, n;
    // A wall belongs to the side it is seen from.
    if (surfaceNormal(p, n)) {
        n = dot(n, v) > 0.0 ? -n : n;
        at.xz += 50.0 * (params.ways[0].xz * n.x + params.ways[1].xz * n.y + params.ways[2].xz * n.z);
    }
    vec2 on = at.xz / 50.0 - 0.5;
    ivec2 base = ivec2(floor(on));
    if (any(greaterThan(abs(vec2(base) - params.roofAt.xy), vec2(60.0))))
        return 1.0; // farther than any room goes
    vec2 f = on - vec2(base);
    float open = 0.0;
    for (int i = 0; i < 4; ++i) {
        ivec2 o = ivec2(i & 1, i >> 1);
        float top = texelFetch(roofs, (base + o) & 127, 0).r;
        vec2 s = mix(1.0 - f, f, vec2(o));
        open += at.y + 60.0 > top ? s.x * s.y : 0.0;
    }
    return open;
}
// What the surface pass says a pixel is made of (material_logic.h MaterialKind); 0 nothing known.
uint kindAt(vec2 p) {
    if (params.surfaceOn.x < 0.5)
        return 0u;
    uint flags = uint(texelFetch(surface, ivec2(clamp(p, params.bounds.xy + 0.5, params.bounds.zw - 0.5)), 0).a * 255.0 + 0.5);
    return (flags & 1u) != 0u ? (flags >> 4u) & 15u : 0u;
}

vec3 worldAt(vec2 p, float w) {
    vec3 v = vec3((p / params.extras.x - params.centre.xy) / params.projection.zw, 1.0) * w;
    return vec3(params.ways[0].w, params.ways[1].w, params.ways[2].w) + params.ways[0].xyz * v.x + params.ways[1].xyz * v.y +
           params.ways[2].xyz * v.z;
}

// Clouds, seen from above as one sheet 200 m up: how thick over a spot of the world, 0 to 1. The
// same sheet is seen in the sky and throws the shadows. Its pattern starts over every 256 cells.
const float kCloudHigh = 4000.0, kCloudCell = 1500.0;
float cloudNoise(vec2 at) {
    vec2 whole = floor(at), f = at - whole;
    f = f * f * (3.0 - 2.0 * f);
    vec4 n;
    for (int i = 0; i < 4; ++i) {
        uvec2 c = uvec2((ivec2(whole) + ivec2(i & 1, i >> 1)) & 255);
        uint h = c.x * 0x8da6b343u ^ c.y * 0xd8163841u;
        h ^= h >> 15u;
        h *= 0x2c1b3c6du;
        h ^= h >> 13u;
        n[i] = float(h & 0xFFFFu) / 65535.0;
    }
    return mix(mix(n.x, n.y, f.x), mix(n.z, n.w, f.x), f.y);
}
float cloudOver(vec2 world) {
    vec2 at = world / kCloudCell + params.clouds.xy;
    float n = 0.54 * cloudNoise(at) + 0.29 * cloudNoise(at * 2.0 + 37.3) + 0.17 * cloudNoise(at * 4.0 + 91.7);
    return smoothstep(0.50, 0.76, n);
}

// The clouds before the sky's own picture, in its own colours: lighter where they are, never a
// colour the place's sky has not. Not low down, where towers and hills are painted on it, and not
// on a dark sky.
vec3 clouded(vec2 p, vec3 color) {
    vec3 way = normalize(worldAt(p, 1.0) - vec3(params.ways[0].w, params.ways[1].w, params.ways[2].w));
    float up = smoothstep(0.10, 0.34, way.y), day = smoothstep(0.38, 0.68, max(color.r, max(color.g, color.b)));
    if (up * day <= 0.0)
        return color;
    float thick = cloudOver(vec2(params.ways[0].w, params.ways[2].w) + way.xz / way.y * kCloudHigh);
    vec3 pale = mix(color / max(max(color.r, max(color.g, color.b)), 0.05), vec3(1.0), 0.68);
    return mix(color, max(color, pale * (0.86 + 0.10 * thick)), thick * up * day * params.look.w);
}

// The sun's share at a pixel: the party's, or under the open sky its own.
float sunAt(vec2 p) {
    float all = sunLeft();
    return params.mirrorAt.w > all ? max(all, params.mirrorAt.w * underSky(p)) : all;
}

// What the sun's shadow leaves of each colour at a pixel (shade_logic.h shadeRatio): the game's
// own light decides, the sun's part taken away and the ambient left, by how much the surface
// faces the sun. Without the game's light, the one fixed shade, as before.
bool surfaceNormal(vec2 p, out vec3 normal);
vec3 depthNormal(vec2 p, out vec3 here);
vec3 gameShade(vec2 p) {
    if (params.ambientLight.w < 0.5)
        return vec3(0.50, 0.54, 0.62);
    vec3 n, here;
    if (!surfaceNormal(p, n))
        n = depthNormal(p, here);
    vec3 l = params.strength.yzw;
    vec3 toSun = vec3(dot(l, params.ways[0].xyz), dot(l, params.ways[1].xyz), dot(l, params.ways[2].xyz));
    float facing = max(dot(normalize(n), toSun), 0.0);
    vec3 a = max(params.ambientLight.rgb, vec3(0.0)), lit = max(params.sunLight.rgb, vec3(0.0)) * facing;
    vec3 r = a / max(a + lit, vec3(1.0e-6));
    return mix(vec3(1.0), max(r, vec3(0.40)), step(vec3(1.0e-6), lit));
}

// A pixel with the sun's shadow and the light its surroundings throw on it. Also for what is
// mirrored, so that a shaded wall is shaded in the water and the metal too. `soft`: how much
// of it there is at all.
// Water throws most of its light back and lets the rest in: a shadow on it is faint, and as dark as
// on stone it wiped the waves out, a black patch with a hard edge (Salgin's pier).
bool own = false; // the pixel being finished, and not what is mirrored in it
float waterUnder(vec2 p, int count);
vec3 inLight(vec2 p, vec3 color, float soft) {
    if (params.extras.z + params.extras.w < 0.5 || soft <= 0.0)
        return color;
    vec4 lit = lightAt(light, params.clock.y, p);
    if (distanceOf(p) > 1.0e5)
        lit = vec4(0.0);
    float bright = luma(color);
    // What lies in shade already has no sun left to lose. The sky still lights it, so
    // it turns a little blue. The same shade at every Effects Strength: made deeper at Rich and
    // Bold it turned people under an awning blue (Dah's video, Zerard).
    if (params.extras.z > 0.5) {
        float more = clamp(params.strength.x - 1.0, 0.0, 1.0), sun = soft * sunAt(p);
        float dark = sun > 0.0 ? shaded(p, lit.a) : 0.0;
        if (own && dark > 0.0 && params.mirrorAt.z > 0.5)
            dark *= 1.0 - 0.75 * waterUnder(p, int(params.mirrorAt.z));
        // A cloud before the sun: a soft part of that same shade, never more than all of it.
        if (own && params.clouds.z > 0.0 && sun > 0.0) {
            vec3 at = worldAt(p, distanceOf(p)), l = params.strength.yzw;
            float under = params.clouds.z * cloudOver(at.xz + l.xz / max(l.y, 0.12) * max(kCloudHigh - at.y + params.ways[1].w, 0.0));
            dark = max(dark, under * smoothstep(0.02, 0.40, lit.a));
        }
        color *= mix(vec3(1.0), gameShade(p), sun * dark * smoothstep(0.06, 0.34, bright));
        // And what the sun reaches it lights, a little warm: the shade made deeper is given back
        // on the sunlit side, so the picture gains depth and not darkness. On the middle tones,
        // where it shows; black stays black and white white. Natural has none (0.7.0).
        float reached = sun * (1.0 - dark) * smoothstep(0.02, 0.20, lit.a);
        color += 2.0 * 0.20 * more * reached * vec3(1.0, 0.96, 0.88) * color * (1.0 - color);
    }
    // Thrown back by the surface's own colour; the brightest have no room for it. At most
    // 1.3 (Natural 0.8): more washes dark corners out.
    return color + soft * min(0.8 * params.strength.x, 1.3) * lit.rgb * (color + 0.04) * (1.0 - 0.8 * bright);
}

// Small waves: how the surface leans at a place in the world.
vec2 leaning(vec2 at, float far) {
    float t = params.clock.x;
    vec2 lean = vec2(0.0);
    const vec4 waves[4] = vec4[4](vec4(0.83, 0.55, 0.11, 1.3), vec4(-0.45, 0.89, 0.17, 1.7),
                                  vec4(0.20, -0.98, 0.29, 2.3), vec4(-0.96, -0.27, 0.43, 2.9));
    for (int i = 0; i < 4; ++i)
        lean += waves[i].xy * cos(dot(waves[i].xy, at) * waves[i].z + t * waves[i].w + float(i) * 1.7 +
                                  1.3 * sin(dot(at, vec2(waves[i].y, -waves[i].x)) * waves[i].z * 0.37));
    return lean * 0.016 / (1.0 + far * 0.0012);
}

// One way a view bounces off the water, followed through the scene's depth to what it
// meets: its colour, and how much of it shows. Nothing where that is off the picture.
vec4 met(vec3 start, vec3 go, float w) {
    vec2 area = params.bounds.zw / params.extras.x, low = params.bounds.xy / params.extras.x;
    float before = 0.0, step = 6.0 + w * 0.02, sure = 0.0;
    vec2 hit = vec2(0.0), inside = vec2(-1.0);
    bool off = false;
    float along = step * 0.5;
    for (int i = 0; i < 18; ++i) {
        vec3 q = start + go * along;
        if (q.z < 5.0)
            break;
        vec2 on = q.xy * params.projection.zw / q.z + params.centre.xy;
        if (any(lessThan(on, low)) || any(greaterThan(on, area))) {
            off = true;
            break;
        }
        inside = on;
        float there = distanceOf(on * params.extras.x);
        if (there < 1.0e5 && go.z > 0.0 && there < w - 2.0) {
            // Someone standing in front: the way goes on behind them.
        } else if (there < 1.0e5 && q.z > there) {
            // Halved down to where it goes in; a gap too wide is only something in front.
            float a = before, b = along;
            vec2 found = on;
            for (int k = 0; k < 5; ++k) {
                float m = 0.5 * (a + b);
                vec3 c = start + go * m;
                found = c.xy * params.projection.zw / c.z + params.centre.xy;
                there = distanceOf(found * params.extras.x);
                if (c.z > there) b = m; else a = m;
            }
            if ((start + go * b).z - there < 1.5 + there * 0.003 + (b - a) * 2.0) {
                hit = found;
                // What stands at the water's edge shows best; the far shore is mostly lost in the waves.
                sure = mix(0.60, 1.0, exp(-b / 400.0));
                break;
            }
        } else if (there > 1.0e5) {
            hit = on;
            sure = 0.6; // the sky, as far as the way goes over it
        }
        before = along;
        along += step;
        step *= 1.38;
    }
    // A way that runs off the picture before meeting anything: what it would meet is not
    // known, so it takes the picture's own colour where it left it, a little. Before, it showed
    // nothing there, and as the camera turned the mirrored things went in and out as they
    // crossed the edge (Dah 2026-12-19).
    bool stand = false;
    if (sure <= 0.0 && off && inside.x >= 0.0) {
        hit = inside;
        sure = 0.35;
        stand = true;
    }
    if (sure <= 0.0)
        return vec4(0.0);
    // Gone towards the picture's edges, past which nothing is known: most of all at the top,
    // where what is tall runs out of it. Not to nothing, but to the stand-in's amount, so that
    // what leaves the picture fades into its edge rather than going out.
    float side = min(hit.x - low.x, area.x - hit.x) / (0.08 * (area.x - low.x));
    float top = (hit.y - low.y) / (0.18 * (area.y - low.y));
    float edge = smoothstep(0.0, 1.0, min(side, 1.0)) * smoothstep(0.0, 1.0, min(top, 1.0));
    sure = stand ? sure : mix(min(sure, 0.35), sure, edge);
    return vec4(inLight(hit * params.extras.x, at(hit * params.extras.x), 1.0), 1.0) * sure;
}

// Whether a frame pixel shows water of a level: what is seen there stands no higher than it, nor
// far below (mirror_logic.h isWater).
bool showsWater(vec2 p, float level) {
    float w = distanceOf(p);
    if (w > 1.0e5)
        return false;
    vec3 v = vec3((p / params.extras.x - params.centre.xy) / params.projection.zw, 1.0);
    float above = params.ways[1].w + (params.ways[0].y * v.x + params.ways[1].y * v.y + params.ways[2].y) * w - level;
    return above < 2.0 + w * 0.004 && above > -120.0;
}

// Finer waves than those the mirror bends by, some 20 to 60 cm long: how they lean.
vec2 fineLeaning(vec2 at) {
    float t = params.clock.x;
    vec2 lean = vec2(0.0);
    const vec4 waves[4] = vec4[4](vec4(0.62, 0.78, 0.52, 2.6), vec4(-0.81, 0.58, 0.71, 3.1),
                                  vec4(0.97, -0.24, 0.93, 3.7), vec4(-0.35, -0.94, 1.27, 4.4));
    for (int i = 0; i < 4; ++i)
        lean += waves[i].xy * cos(dot(waves[i].xy, at) * waves[i].z + t * waves[i].w + float(i) * 2.1 +
                                  1.7 * sin(dot(at, vec2(waves[i].y, -waves[i].x)) * waves[i].z * 0.29 + t * 0.4));
    return lean * 0.024;
}

bool showsWater(vec2 p, float level);
// The water's own picture under finer waves: bent and lit by them, a light line where it meets
// what stands in it, and the sun's glints. `place`: the spot of its surface, `w` away.
vec3 watered(vec2 p, vec3 color, vec3 place, vec3 from, vec2 along, float w, float level, float seenAt) {
    vec3 right = params.ways[0].xyz;
    // How much of the water a pixel takes in, away from the eye: waves near that long are left to
    // rest, or they blink.
    float pixel = w / (params.projection.w * params.extras.x * max(-from.y, 0.02));
    float near = (1.0 - smoothstep(0.7, 2.2, pixel)) * (1.0 - smoothstep(700.0, 1500.0, w)), much = params.water.x;
    vec2 fine = near > 0.0 ? fineLeaning(place.xz) : vec2(0.0);
    if (near > 0.0) {
        vec2 slide = 14.0 * much * near * vec2(dot(fine, normalize(right.xz + vec2(1.0e-5))), -dot(fine, along) * -from.y);
        vec2 q = p + slide / w * params.projection.zw * params.extras.x;
        if (showsWater(q, level))
            color += at(q) - at(p);
        color = max(color * (1.0 + 1.9 * much * near * dot(fine, vec2(0.6, 0.8))), vec3(0.0));
    }
    // The shore: where little water lies over what is seen in it. (Water that leaves its own depth
    // hides how deep it is; it has none.)
    float deep = seenAt < 1.0e5 ? -from.y * (seenAt - w) * length(vec3((p / params.extras.x - params.centre.xy) / params.projection.zw, 1.0)) : 1.0e3;
    if (params.water.z > 0.0 && deep > 0.4 && deep < 14.0 && w < 900.0 && kindAt(p) != 3u) {
        float edge = 5.0 + 1.6 * sin(params.clock.x * 0.9 + dot(place.xz, vec2(0.05, 0.037))) + 30.0 * (fine.x + fine.y);
        float line = smoothstep(0.4, 1.2, deep) * (1.0 - smoothstep(0.45 * edge, edge, deep)) * (1.0 - smoothstep(500.0, 900.0, w));
        color += (1.0 - color) * params.water.z * line * (0.35 + 0.65 * smoothstep(0.05, 0.45, luma(color)));
    }
    vec3 sun = params.strength.yzw;
    // The waves gather the sun into a net of light on a shallow bottom.
    if (params.look.x > 3.5 && params.water.y > 0.0 && dot(sun, sun) > 0.5 && deep > 1.0 && deep < 70.0 && w < 1100.0 && kindAt(p) != 3u) {
        vec2 bed = worldAt(p, seenAt).xz * 0.16;
        float t = params.clock.x * 0.8;
        vec2 bent = bed + vec2(sin(bed.y * 1.3 + t), cos(bed.x * 1.1 - 0.8 * t)) * 0.9;
        float net = abs(sin(bent.x + 0.6 * sin(bent.y * 1.7 + 0.7 * t)) + sin(bent.y * 1.2 - 0.6 * t + 0.7 * sin(bent.x * 1.4)));
        net = 1.0 - smoothstep(0.0, 0.55, net);
        float strong = near * smoothstep(1.0, 8.0, deep) * (1.0 - smoothstep(35.0, 70.0, deep)) * (1.0 - smoothstep(700.0, 1100.0, w));
        if (net * strong > 0.01)
            color += (1.0 - color) * (color + 0.05) * 0.8 * net * strong * sunAt(p) * (1.0 - shaded(p, max(lightAt(light, params.clock.y, p).a, 0.5)));
    }
    if (params.water.y > 0.0 && dot(sun, sun) > 0.5) {
        vec2 lean = leaning(place.xz, w) * 1.3 + fine * 1.4;
        float mean = dot(reflect(from, vec3(0.0, 1.0, 0.0)), sun);
        // Sparks where a wave throws the sun here; far off, where a pixel has many, their mean.
        float spark = 0.0;
        if (mean > 0.70)
            spark = smoothstep(0.982, 0.997, dot(reflect(from, normalize(vec3(lean.x, 1.0, lean.y))), sun));
        float glint = mix(0.16 * smoothstep(0.90, 0.995, mean), spark, near);
        if (glint > 0.004) {
            float room = lightAt(light, params.clock.y, p).a;
            glint *= sunAt(p) * (1.0 - shaded(p, max(room, 0.5)));
            color += (1.0 - color) * vec3(1.0, 0.96, 0.86) * min(0.75 * params.water.y * glint, 0.85);
        }
    }
    return color;
}

// What the water shows of the scene above it. Four ways a little apart, as small waves
// throw them: what is mirrored has soft, broken edges and not a cut-out's.
vec3 reflected(vec2 p, vec3 color) {
    vec2 gs = p / params.extras.x;
    vec3 v = vec3((gs - params.centre.xy) / params.projection.zw, 1.0);
    vec3 right = params.ways[0].xyz, down = params.ways[1].xyz, ahead = params.ways[2].xyz;
    vec3 eye = vec3(params.ways[0].w, params.ways[1].w, params.ways[2].w);
    vec3 way = right * v.x + down * v.y + ahead * v.z;
    float w = 1.0e6, seenAt = distanceOf(p), level = 0.0;
    for (int i = 0; i < int(params.extras.y); ++i) {
        float y = params.levels[i >> 2][i & 3];
        float t = (y - eye.y) / way.y;
        if (eye.y < y + 1.0 || t <= 0.0 || t > w)
            continue;
        vec2 at = eye.xz + way.xz * t;
        if (all(greaterThan(at, params.waters[i].xy)) && all(lessThan(at, params.waters[i].zw))) {
            w = t;
            level = y;
        }
    }
    // Something stands before the water (the surface itself may have written its depth).
    if (w > 1.0e5 || seenAt < w - 1.5 - w * 0.004)
        return color;
    // Or what is seen lies far below its level: no water is drawn here, only its height known.
    if (seenAt < 1.0e5 && -way.y * (seenAt - w) > 120.0)
        return color;
    vec3 place = eye + way * w, from = normalize(way), start = v * w;
    vec2 lean = leaning(place.xz, w), along = normalize(way.xz + vec2(1.0e-5));
    if (params.look.x > 0.5) {
        color = watered(p, color, place, from, along, w, level, seenAt);
        if (params.water.w < 0.5) // no reflections wanted
            return color;
        float pixel = w / (params.projection.w * params.extras.x * max(-from.y, 0.02));
        lean += 0.35 * params.water.x * (1.0 - smoothstep(0.7, 2.2, pixel)) * fineLeaning(place.xz);
    }
    vec4 sum = vec4(0.0);
    // From 3x on a pixel of the screen is several here: two of the ways each, in turn.
    bool turns = params.extras.x > 2.5;
    bool drawn = params.mirrorAt.x > 0.5 && abs(level - params.mirrorAt.y) < 0.5;
    int first = turns ? (int(p.x) + int(p.y)) & 1 : 0, by = turns ? 2 : 1;
    for (int i = first; i < 4; i += by) {
        vec2 tilt = lean * (0.7 + 0.2 * float(i)) + along * (float(i) - 1.5) * 0.016 +
                    vec2(-along.y, along.x) * (i == 0 || i == 3 ? 0.02 : -0.02);
        if (drawn) {
            // The scene drawn upside down under the water lies there as the water shows it; a wave
            // that leans moves what is seen by as much.
            vec2 shift = 0.6 * vec2(dot(tilt, normalize(right.xz + vec2(1.0e-5))), dot(tilt, along));
            vec4 there = textureLod(mirror, (gs + shift * params.projection.zw) * params.extras.x / vec2(textureSize(frame, 0)), 0.0);
            if (there.a > 0.5) {
                sum += vec4(there.rgb / there.a, 1.0) * 0.85;
                continue;
            }
        }
        vec3 off = reflect(from, normalize(vec3(tilt.x, 1.0, tilt.y)));
        off.y = max(off.y, 0.02);
        off = normalize(off);
        sum += met(start, vec3(dot(off, right), dot(off, down), dot(off, ahead)), w);
    }
    if (sum.a <= 0.0)
        return color;
    vec3 other = sum.rgb / sum.a;
    float slant = 1.0 - clamp(-from.y, 0.0, 1.0);
    float much = (0.14 + 0.76 * slant * slant) * sum.a * (turns ? 0.5 : 0.25);
    // The water's own waves go over what it mirrors, light and dark.
    float reach = 7.0 * params.extras.x;
    // Told from the water about it alone: someone standing before it, or a pier, left the shape of
    // their outline on it that far aside (Dah 2026-12-25).
    float mean = 0.0, count = 0.0;
    for (int i = 0; i < 4; ++i) {
        vec2 q = p + (i < 2 ? vec2(reach, 0.0) : vec2(0.0, reach * 0.6)) * ((i & 1) == 0 ? 1.0 : -1.0);
        if (params.roofAt.z > 0.5 && !showsWater(q, level))
            continue;
        mean += luma(at(q));
        count += 1.0;
    }
    mean = count > 0.0 ? mean / count : luma(color);
    other *= clamp((luma(color) + 0.03) / (mean + 0.03), 0.55, 1.5);
    return min(mix(color, other, much), vec3(1.0));
}

// What the surface pass has at a frame pixel (surface_logic.h): false where it has nothing.
bool surfaceAt(vec2 p, out vec4 s) {
    if (params.surfaceOn.x < 0.5)
        return false;
    s = texelFetch(surface, ivec2(clamp(p, params.bounds.xy + 0.5, params.bounds.zw - 0.5)), 0);
    return (uint(s.a * 255.0 + 0.5) & 1u) != 0u;
}

// Its normal there in the view (right, down, ahead), as the depth's below.
bool surfaceNormal(vec2 p, out vec3 normal) {
    vec4 s;
    if (!surfaceAt(p, s))
        return false;
    vec2 e = s.xy * 2.0 - 1.0;
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0)
        n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    n = normalize(n);
    normal = normalize(vec3(dot(n, params.ways[0].xyz), dot(n, params.ways[1].xyz), dot(n, params.ways[2].xyz)));
    return true;
}

// How much of the surface the game's fog leaves at a pixel (the surface pass has it): 1 none of
// it fogged, or wherever the fog is not to be taken out.
float fogAt(vec2 p) {
    vec4 s;
    if (params.fog.w < 0.5 || !surfaceAt(p, s))
        return 1.0;
    return s.b;
}

// The surface under the fog (surface_logic.h unfogged): c = f * surface + (1 - f) * fog.
vec3 unfogged(vec3 c, float f) {
    return clamp((c - params.fog.rgb * (1.0 - f)) / max(f, 1.0 / 255.0), 0.0, 1.0);
}

// The normal from the depth around a frame pixel, as mirrored() has always taken it.
vec3 depthNormal(vec2 p, out vec3 here) {
    float s = params.extras.x;
    #define DEPTH_PLACE(q) (vec3(((q) / s - params.centre.xy) / params.projection.zw, 1.0) * distanceOf(q))
    here = DEPTH_PLACE(p);
    vec3 l = here - DEPTH_PLACE(p - vec2(s, 0.0)), r = DEPTH_PLACE(p + vec2(s, 0.0)) - here;
    vec3 u = here - DEPTH_PLACE(p - vec2(0.0, s)), d = DEPTH_PLACE(p + vec2(0.0, s)) - here;
    vec3 across = abs(l.z) < abs(r.z) ? l : r, down = abs(u.z) < abs(d.z) ? u : d;
    vec3 normal = normalize(cross(down, across));
    return dot(normal, here) > 0.0 ? -normal : normal;
}

// How much a colour looks like metal: grey (steel, silver, glass) or yellow to brown (gold,
// brass, bronze), 0 to 1. What else the game marks as mirroring, such as Deego's green
// clothes, keeps the Natural amount whatever Effects Strength says.
float metalLook(vec3 c) {
    float high = max(c.r, max(c.g, c.b)), low = min(c.r, min(c.g, c.b));
    float spread = high - low, saturation = spread / max(high, 1.0e-3);
    float grey = 1.0 - smoothstep(0.18, 0.42, saturation);
    // Hue from red towards green, in degrees, where red is the highest and blue the lowest.
    float hue = c.r >= high && c.b <= c.g ? 60.0 * (c.g - c.b) / max(spread, 1.0e-3) : -1.0;
    float gold = smoothstep(12.0, 24.0, hue) * (1.0 - smoothstep(52.0, 64.0, hue));
    return max(grey, gold);
}

// What metal and glass show of the scene: by the surface's lean, from the depths around, and
// more the more aslant it is seen. Its own painted picture says how polished it is.
vec3 mirrored(vec2 p, vec3 color, float polish) {
    float s = params.extras.x, w = distanceOf(p);
    if (w > 1.0e5)
        return color;
    #define PLACE(q) (vec3(((q) / s - params.centre.xy) / params.projection.zw, 1.0) * distanceOf(q))
    vec3 here = PLACE(p);
    vec3 l = here - PLACE(p - vec2(s, 0.0)), r = PLACE(p + vec2(s, 0.0)) - here;
    vec3 u = here - PLACE(p - vec2(0.0, s)), d = PLACE(p + vec2(0.0, s)) - here;
    vec3 across = abs(l.z) < abs(r.z) ? l : r, down = abs(u.z) < abs(d.z) ? u : d;
    vec3 normal = normalize(cross(down, across));
    if (dot(normal, here) > 0.0)
        normal = -normal;
    vec3 drawn;
    if (surfaceNormal(p, drawn))
        normal = dot(drawn, here) > 0.0 ? -drawn : drawn;
    vec3 from = normalize(here), go = reflect(from, normal);
    // Brushed, not a mirror: two ways a little apart.
    vec3 aside = normalize(cross(go, normal) + vec3(1.0e-4));
    vec4 sum = met(here + normal * (0.5 + w * 0.004), normalize(go + aside * 0.05), w) +
               met(here + normal * (0.5 + w * 0.004), normalize(go - aside * 0.05), w);
    // Metal throws things back in its own colour.
    vec3 own = color / max(max(color.r, max(color.g, color.b)), 0.05);
    vec3 result = color;
    if (sum.a > 0.0) {
        vec3 other = sum.rgb / sum.a;
        float aslant = 1.0 - clamp(-dot(from, normal), 0.0, 1.0), bright = luma(color);
        // Effects Strength: up to 1.6 times at Rich and 2.2 at Bold on what looks like metal.
        float boost = 1.0 + 1.2 * (params.strength.x - 1.0) * metalLook(color);
        float much = min(polish * (0.12 + 0.50 * aslant * aslant) * boost, 0.85) * min(0.5 * sum.a, 1.0) * smoothstep(0.02, 0.30, bright);
        result = min(mix(color, other * mix(vec3(1.0), own, 0.6), much), vec3(1.0));
    }
    // At Rich and Bold the sun glints on it, where the way it mirrors leads to the sun and the
    // sun's shadow says the sun reaches it (not in shade, not turned away): the shadows and the
    // shine as one light. Natural has none, as 0.7.0.
    float glinting = 0.5 * (params.strength.x - 1.0) * polish * metalLook(color);
    if (glinting > 0.0 && params.extras.z > 0.5 && dot(params.strength.yzw, params.strength.yzw) > 0.5) {
        vec3 world = params.ways[0].xyz * go.x + params.ways[1].xyz * go.y + params.ways[2].xyz * go.z;
        float toward = pow(max(dot(normalize(world), params.strength.yzw), 0.0), 48.0);
        if (toward > 0.01) {
            float room = lightAt(light, params.clock.y, p).a;
            float sunlit = (1.0 - shaded(p, room)) * smoothstep(0.02, 0.20, room) * sunAt(p);
            vec3 glint = vec3(1.0, 0.95, 0.85) * mix(vec3(1.0), own, 0.5) * toward * sunlit * glinting;
            result += (1.0 - result) * min(glint, vec3(0.6));
        }
    }
    return result;
}

// The place's own metal: plates, pipes and machines, told by their textures (material_logic.h).
// Much fainter than what the game marks as shining, worn hulls fainter still, and only what is
// grey or golden in the picture: rust and paint do not shine. One way, by its triangle's lean.
vec3 metalWall(vec2 p, vec3 color, float polish) {
    float w = distanceOf(p);
    vec3 normal;
    if (w > 1600.0 || !surfaceNormal(p, normal))
        return color;
    vec3 here = vec3((p / params.extras.x - params.centre.xy) / params.projection.zw, 1.0) * w, from = normalize(here);
    normal = dot(normal, here) > 0.0 ? -normal : normal;
    float aslant = 1.0 - clamp(-dot(from, normal), 0.0, 1.0);
    float much = polish * metalLook(color) * (0.10 + 0.60 * aslant * aslant) * smoothstep(0.02, 0.25, luma(color)) *
                 (1.0 - smoothstep(1000.0, 1600.0, w));
    if (much < 0.012)
        return color;
    vec4 other = met(here + normal * (0.5 + w * 0.004), reflect(from, normal), w);
    if (params.fireLook.w > 0.5) {
        // Brushed metal throws a view a little up and down as well.
        vec3 lifted = normalize(normal + 0.07 * vec3(params.ways[0].y, params.ways[1].y, params.ways[2].y));
        vec4 second = met(here + normal * (0.5 + w * 0.004), reflect(from, lifted), w);
        other = 0.6 * other + 0.4 * second;
    }
    // The sun on it, outdoors: a wide soft sheen in the metal's own colour.
    vec3 sun = params.strength.yzw;
    if (dot(sun, sun) > 0.5) {
        vec3 toSun = vec3(dot(sun, params.ways[0].xyz), dot(sun, params.ways[1].xyz), dot(sun, params.ways[2].xyz));
        float sheen = pow(max(dot(reflect(from, normal), toSun), 0.0), 14.0) * polish * metalLook(color);
        if (sheen > 0.01)
            color += (1.0 - color) * color * 1.6 * sheen * sunAt(p) * (1.0 - shaded(p, max(lightAt(light, params.clock.y, p).a, 0.5)));
    }
    if (other.a <= 0.0)
        return color;
    vec3 tint = color / max(max(color.r, max(color.g, color.b)), 0.05);
    return min(mix(color, other.rgb / other.a * mix(vec3(1.0), tint, 0.6), much * min(other.a, 1.0)), vec3(1.0));
}

// Whether a person stands between a spot and a fire: looking for one in the picture takes ten reads
// a fire, on a floor that is nearly all of it lit.
bool someoneBetween(vec3 place, vec3 fire) {
    vec3 to = fire - place;
    float far = length(to), level = length(to.xz), reach = clamp(far - 8.0, 0.0, 110.0) * level / max(far, 1.0);
    vec2 way = to.xz / max(level, 1.0e-3);
    for (int j = 0; j < int(params.fireLook.z); ++j) {
        vec2 off = params.people[j].xy - place.xz;
        if (length(off - way * clamp(dot(off, way), 0.0, reach)) < params.people[j].w + 14.0)
            return true;
    }
    return false;
}

// The fires near by (fire_logic.h). The game has painted their glow on the place and left people
// out of it: they are lit here, from the side the fire is on; and on the place itself they throw
// their shadow into that glow, found by looking from the spot towards the fire for someone.
vec3 byFire(vec2 p, vec3 color) {
    float w = distanceOf(p);
    vec4 s;
    if (w > 1500.0 || !surfaceAt(p, s))
        return color;
    bool person = ((uint(s.a * 255.0 + 0.5) >> 4u) & 15u) == 7u;
    if (!person && (params.fireLook.y <= 0.0 || params.fireLook.z <= 0.0 || luma(color) <= 0.05))
        return color;
    vec3 place = worldAt(p, w), eye = vec3(params.ways[0].w, params.ways[1].w, params.ways[2].w), n = vec3(0.0);
    // Most of the picture is near no fire, or has nobody between it and one: seen first, cheaply.
    int wanted = 0;
    for (int i = 0; i < int(params.look.z); ++i)
        if (length(params.fires[i].xyz - place) < params.fires[i].w)
            wanted |= 1 << i;
    if (wanted == 0)
        return color;
    vec3 seen;
    if (surfaceNormal(p, seen)) {
        n = params.ways[0].xyz * seen.x + params.ways[1].xyz * seen.y + params.ways[2].xyz * seen.z;
        n = dot(n, place - eye) > 0.0 ? -n : n;
    }
    vec3 rounded;
    if (params.roofAt.w > 0.5 && smoothWay(p, rounded))
        n = rounded;
    vec3 bright = vec3(0.0), wall = vec3(0.0);
    float dark = 0.0;
    for (int i = 0; i < int(params.look.z); ++i) {
        vec3 to = params.fires[i].xyz - place;
        float far = length(to), fall = clamp(1.0 - far / params.fires[i].w, 0.0, 1.0) * params.fireLit[i];
        fall *= fall;
        if (fall <= 0.002 || (wanted & (1 << i)) == 0)
            continue;
        to /= max(far, 1.0);
        if (person) {
            bright += fall * max((dot(n, to) + 0.30) / 1.30, 0.0) * params.fireColours[i].rgb;
            continue;
        }
        // What is turned to it takes a little more than the glow painted there, what is turned away less.
        wall += fall * (dot(n, to) - 0.25) * (params.fireColours[i].w < 0.5 ? vec3(1.0, 0.72, 0.42) : params.fireColours[i].w > 1.5 ? 2.2 * params.fireColours[i].rgb : 0.35 + 0.65 * params.fireColours[i].rgb);
        // A wisp has no glow painted there for anyone to stand in.
        if (params.fireColours[i].w > 1.5 || !someoneBetween(place, params.fires[i].xyz))
            continue;
        float hidden = 0.0, reach = min(far - 8.0, 110.0);
        for (int k = 0; k < 7 && reach > 0.0; ++k) {
            float on = reach * (float(k) + 0.6) / 7.0;
            vec3 q = place + n * 1.5 + to * on - eye;
            q = vec3(dot(q, params.ways[0].xyz), dot(q, params.ways[1].xyz), dot(q, params.ways[2].xyz));
            if (q.z < 5.0)
                break;
            vec2 at = (q.xy * params.projection.zw / q.z + params.centre.xy) * params.extras.x;
            if (any(lessThan(at, params.bounds.xy)) || any(greaterThan(at, params.bounds.zw)))
                break;
            float behind = q.z - distanceOf(at);
            // Behind the front of someone, and not farther than a person is thick.
            if (behind > 0.5 && behind < 16.0 && kindAt(at) == 7u)
                hidden += 0.60 * (1.0 - 0.6 * on / 110.0);
        }
        dark += fall * min(hidden, 1.0);
    }
    if (person)
        return min(color * (1.0 + params.fireLook.x * 2.2 * bright), max(color, vec3(0.96)));
    // Leaves face anywhere, and what is bright already is lit.
    uint kind = kindAt(p);
    if (kind != 2u && kind != 3u && kind != 6u)
        color *= 1.0 + params.fireLook.y * clamp(wall * 1.3, -0.35, 0.9) * (1.0 - smoothstep(0.35, 0.9, luma(color)));
    // Out of the painted glow alone: what is dark already has none.
    return color * (1.0 - params.fireLook.y * min(dark * 1.6, 1.0) * smoothstep(0.05, 0.28, luma(color)) * vec3(0.85, 0.95, 1.0));
}

// The surface's smooth way (native_mesh.frag, with Surface Detail); false: none known there.
bool smoothWay(vec2 p, out vec3 n) {
    vec2 s = texelFetch(detail, ivec2(clamp(p, params.bounds.xy + 0.5, params.bounds.zw - 0.5)), 0).gb;
    if (s.x + s.y < 0.002)
        return false;
    vec2 e = s * 2.0 - 1.0;
    n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0)
        n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    n = normalize(n);
    return true;
}

// The light a surface takes by the way it faces, times its colour (Surface Detail). The game lights
// the place by its corners' painted colours alone, most of them alike all round, and a pillar is as
// flat as its picture. 1 on level ground, which keeps the game's light: brighter towards the
// sun, darker and a little cooler away from it, darkest what looks down. The edges that stand out
// catch a little light, the corners a little dark. In the shade the sky's part is left.
vec3 form(vec2 p) {
    float much = floor(params.roofAt.w - 1.0 + 0.001) * 0.01, edge = (params.roofAt.w - 1.0 - floor(params.roofAt.w - 1.0 + 0.001)) * 4.0;
    vec3 n;
    uint kind = kindAt(p);
    // Leaves are cards facing anywhere: what stands out of them takes light, what lies deeper less.
    if (kind == 2u) {
        float w = distanceOf(p), size = min(14.0 * params.projection.z * params.extras.x / w, 60.0);
        float shows = much * smoothstep(3.0, 8.0, size) * (1.0 - smoothstep(1400.0, 2400.0, w));
        if (shows <= 0.0)
            return vec3(1.0);
        float deep = 0.0, count = 0.0;
        for (int i = 0; i < 6; ++i) {
            float a = 2.3999632 * float(i) + 0.4;
            vec2 at = p + vec2(cos(a), sin(a)) * size * sqrt((float(i) + 0.7) / 6.0);
            if (kindAt(at) != 2u)
                continue;
            deep += clamp((w - distanceOf(at)) / 16.0, -1.0, 1.0);
            count += 1.0;
        }
        deep /= max(count, 3.0);
        return vec3(1.0) + shows * (deep > 0.0 ? -0.55 * deep * vec3(1.0, 0.92, 0.90) : -0.40 * deep * vec3(1.05, 1.0, 0.70));
    }
    // Water has its own light, and so have our blades.
    if (kind == 3u || kind == 6u || !smoothWay(p, n))
        return vec3(1.0);
    float w = distanceOf(p);
    vec3 l = dot(params.strength.yzw, params.strength.yzw) > 0.01 ? normalize(params.strength.yzw) : vec3(0.352, 0.854, 0.382);
    // From a middling height always: a sun right overhead would leave every wall alike and dark.
    float level = length(l.xz);
    l = level > 0.05 ? vec3(l.xz / level * 0.835, 0.55).xzy : vec3(0.565, 0.55, 0.615);
    float sun = dot(n, l) - l.y, sky = 0.5 * n.y - 0.5;
    float lean = sun * (sun > 0.0 ? 0.55 : 0.20) + sky * 0.07;
    if (kind == 7u)
        lean *= 0.55; // people have the game's own light on them as well
    vec3 lit = vec3(1.0) + much * lean * vec3(1.06, 1.0, 0.88);
    // How the surface turns about here, on spots some 5 cm away: out is an edge, in a corner.
    float reach = min(1.1 * params.projection.z * params.extras.x / w, 7.0);
    float shows = edge * smoothstep(1.0, 2.5, reach) * (kind == 7u ? 0.4 : 1.0);
    if (shows > 0.01) {
        vec3 right = params.ways[0].xyz, down = params.ways[1].xyz;
        float turn = 0.0;
        vec2 mine = texelFetch(detail, ivec2(p), 0).gb;
        for (int i = 0; i < 4; ++i) {
            vec2 o = vec2((i & 1) == 0 ? 0.92 : -0.38, (i & 1) == 0 ? 0.38 : 0.92) * (i < 2 ? reach : -reach);
            vec3 there;
            // Most of the picture is flat: the same way there turns nothing, whatever lies between.
            if (texelFetch(detail, ivec2(clamp(p + o, params.bounds.xy + 0.5, params.bounds.zw - 0.5)), 0).gb == mine)
                continue;
            if (abs(distanceOf(p + o) - w) > 2.5 + w * 0.006 || !smoothWay(p + o, there))
                continue;
            turn += dot(there - n, right * o.x + down * o.y) / reach;
        }
        turn = clamp(turn / 2.8, -1.0, 1.0);
        lit *= 1.0 + shows * (turn > 0.0 ? 0.30 : 0.26) * turn;
    }
    return lit;
}

// Where a level of water lies under a pixel and shows (as reflected() finds it): 1, or 0.
float waterUnder(vec2 p, int count) {
    vec2 gs = p / params.extras.x;
    vec3 v = vec3((gs - params.centre.xy) / params.projection.zw, 1.0);
    vec3 way = params.ways[0].xyz * v.x + params.ways[1].xyz * v.y + params.ways[2].xyz * v.z;
    vec3 eye = vec3(params.ways[0].w, params.ways[1].w, params.ways[2].w);
    float w = 1.0e6, seenAt = distanceOf(p);
    for (int i = 0; i < count; ++i) {
        float y = params.levels[i >> 2][i & 3];
        float t = (y - eye.y) / way.y;
        if (eye.y < y + 1.0 || t <= 0.0 || t > w)
            continue;
        vec2 at = eye.xz + way.xz * t;
        if (all(greaterThan(at, params.waters[i].xy)) && all(lessThan(at, params.waters[i].zw)))
            w = t;
    }
    if (w > 1.0e5 || seenAt < w - 1.5 - w * 0.004)
        return 0.0;
    return seenAt < 1.0e5 && -way.y * (seenAt - w) > 120.0 ? 0.0 : 1.0;
}

// What Surface Detail makes of a frame pixel: 1 nothing. Water has none: its waves are not the
// picture of a hard surface.
float detailAt(vec2 p) {
    if (params.roofAt.w < 0.5)
        return 1.0;
    float factor = texelFetch(detail, ivec2(p), 0).r * (255.0 / 128.0);
    int waters = int(max(params.extras.y, params.mirrorAt.z));
    if (factor != 1.0 && waters > 0)
        factor = mix(factor, 1.0, waterUnder(p, waters));
    return factor;
}

// One effect by itself in place of the picture (sdlgpu_window.h EffectsView). `color`: the
// picture, shown dim under what is not the effect's.
vec3 effectsView(int view, vec2 p, vec3 color) {
    bool sky = distanceOf(p) > 1.0e5;
    float room = sky ? 0.0 : lightAt(light, params.clock.y, p).a;
    if (view == 1) // as RG_SUN_ALONE has always shown it
        return vec3(room * 0.5, shaded(p, room), params.clock.z > 0.0 ? lightAt(shafts, params.clock.z, p).r : 0.0);
    if (view == 2)
        return vec3(params.sizes.z > 0.5 ? open(p) : 1.0);
    if (view == 3)
        return vec3(room);
    if (view == 4)
        return vec3(params.extras.z > 0.5 ? shaded(p, room) : 0.0);
    if (view == 5) {
        if (sky || params.extras.z < 0.5)
            return luma(color) * vec3(0.3);
        float w = distanceOf(p);
        vec3 v = vec3((p / params.extras.x - params.centre.xy) / params.projection.zw, 1.0) * w;
        vec3 at = vec3(params.ways[0].w, params.ways[1].w, params.ways[2].w) + params.ways[0].xyz * v.x +
                  params.ways[1].xyz * v.y + params.ways[2].xyz * v.z;
        vec2 on = vec2(dot(params.sunAxes[0].xyz, at), dot(params.sunAxes[1].xyz, at));
        vec3 box = vec3(1.0, 0.15, 0.15); // off both boxes
        for (int b = 1; b >= 0; --b) {
            vec2 c = (on - params.sunBoxes[b].xy) * params.sunBoxes[b].z;
            if (max(abs(c.x), abs(c.y)) <= 0.98)
                box = b == 0 ? vec3(0.2, 1.0, 0.3) : vec3(0.25, 0.45, 1.0);
        }
        return box * (1.0 - 0.65 * shaded(p, max(room, 0.5)));
    }
    if (view == 6)
        return vec3(params.clock.z > 0.0 ? min(2.0 * lightAt(shafts, params.clock.z, p).r, 1.0) : 0.0);
    if (view == 7)
        return sky ? vec3(0.0) : min(2.0 * lightAt(light, params.clock.y, p).rgb, vec3(1.0));
    if (view == 8)
        return vec3(params.last.z > 0.5 ? texelFetch(shine, ivec2(p), 0).r : 0.0);
    if (view == 9)
    {
        if (params.extras.y < 0.5 || waterUnder(p, int(params.extras.y)) < 0.5)
            return luma(color) * vec3(0.3);
        // What the water's mirror holds there; cyan where nothing, or without one.
        vec4 there = params.mirrorAt.x > 0.5 ? textureLod(mirror, p / vec2(textureSize(frame, 0)), 0.0) : vec4(0.0);
        return there.rgb + (1.0 - there.a) * vec3(0.1, 0.9, 1.0);
    }
    if (view == 10) {
        float much = params.last.x > 0.5 ? 1.0 - smoothstep(0.12, 0.40, texelFetch(light, ivec2(0), 0).a) : 1.0;
        return vec3(sunAt(p), params.last.y, much);
    }
    if (view == 11 || view == 12) {
        vec3 own;
        if (sky || !surfaceNormal(p, own))
            return vec3(0.0);
        if (view == 11)
            return own * 0.5 + 0.5;
        vec3 here, fromDepth = depthNormal(p, here);
        if (dot(own, here) > 0.0)
            own = -own;
        // Black: they agree; mid grey: 5 degrees apart; white: 10 or more.
        return vec3(clamp(degrees(acos(clamp(dot(own, fromDepth), -1.0, 1.0))) / 10.0, 0.0, 1.0));
    }
    if (view == 13) {
        vec4 s;
        return surfaceAt(p, s) ? vec3(s.b) : vec3(0.8, 0.1, 0.1);
    }
    if (view == 15)
        return vec3(0.5 * detailAt(p));
    if (view == 16) {
        const vec3 shown[11] = vec3[11](vec3(0.12), vec3(0.3, 0.9, 0.2), vec3(0.05, 0.45, 0.1), vec3(0.1, 0.4, 1.0),
                                      vec3(1.0), vec3(0.55), vec3(1.0, 0.95, 0.2), vec3(1.0, 0.2, 0.15), vec3(0.6, 0.75, 0.1), vec3(1.0, 0.75, 0.35), vec3(0.8, 0.3, 1.0));
        return shown[min(kindAt(p), 10u)] * (0.4 + 0.6 * luma(color));
    }
    if (view == 17)
        return sky || params.roofAt.w <= 1.0 ? vec3(0.5) : 0.5 * form(p);
    if (view == 14)
        return params.ambientLight.w > 0.5 ? gameShade(p) : vec3(0.5);
    return color;
}

// The mist on a dungeon's floor: as much of it as the way from the eye goes through, thinner the
// higher, in slow banks. It takes the light of what burns near.
vec3 misted(vec2 p, vec3 color, float much) {
    float w = distanceOf(p);
    if (w > 1.0e5)
        return color;
    vec3 place = worldAt(p, w);
    float high = params.mist.z, eye = max(params.ways[1].w - params.mist.y, 0.0), here = max(place.y - params.mist.y, -high);
    float way = min(w, 450.0), climb = (here - eye) / high;
    float through = abs(climb) < 0.01 ? exp(-eye / high) : (exp(-eye / high) - exp(-here / high)) / climb;
    float amount = params.mist.x * through * way * 0.0220;
    if (amount < 0.004)
        return color;
    vec2 at = place.xz / 95.0;
    float banks = 0.6 * cloudNoise(at + params.mist.w * vec2(0.8, 0.6) + 40.0);
    // (The finer banks where the mist is thick enough to see them in.)
    banks += amount < 0.03 ? 0.2 : 0.4 * mix(0.5, cloudNoise(at * 2.3 - params.mist.w * vec2(0.5, 0.9) * 1.7 + 90.0), smoothstep(0.03, 0.08, amount));
    amount = (1.0 - exp(-amount * (0.35 + 1.3 * smoothstep(0.25, 0.75, banks)))) * 0.62;
    vec3 light = params.mistColour.rgb;
    for (int i = 0; i < int(params.look.z); ++i) {
        if (params.fireLit[i] <= 0.0)
            continue;
        float fall = clamp(1.0 - length(params.fires[i].xyz - place) / (1.15 * params.fires[i].w), 0.0, 1.0);
        light += 0.42 * fall * fall * params.fireLit[i] * params.fireColours[i].rgb;
    }
    return mix(color, min(light, vec3(0.9)), amount * much);
}

void main() {
    vec2 p = gl_FragCoord.xy;
    vec3 color = vec3(1.0);
    // None of this belongs on a picture washed out to white.
    float much = params.last.x > 0.5 ? 1.0 - smoothstep(0.12, 0.40, texelFetch(light, ivec2(0), 0).a) : 1.0;
    float most = 0.0;
    float fogged = fogAt(p);
    if (params.sizes.w < 0.5 && params.sizes.y > 0.5) {
        color = params.sizes.y > 1.5 ? smoothed(p) : at(p);
        float extras = params.centre.w;
        float scale = floor(extras / 100.0), sharpen = mod(extras, 10.0);
        // About one GS pixel: the game's detail, bilinear at higher scales, spreads that far.
        float step = max(1.0, floor(scale * 0.8));
        if (sharpen > 0.5)
            color = sharpened(p, color, sharpen > 1.5 ? 1.6 : 0.9, step);
        // Surface Detail on the surface alone, under the fog (detail_logic.h detailed), and not on
        // what glows over it, as the occlusion below. After the smoothing, which would wipe it.
        if (params.roofAt.w > 0.5 && much > 0.0) {
            float glow = smoothstep(0.85, 1.0, max(color.r, max(color.g, color.b)));
            float factor = mix(1.0, detailAt(p), much * (1.0 - glow));
            vec3 fogOver = fogged < 0.999 ? (1.0 - fogged) * params.fog.rgb : vec3(0.0);
            color = clamp(color + (factor - 1.0) * (color - fogOver), 0.0, 1.0);
        }
        if (params.roofAt.w > 1.0 && much > 0.0 && distanceOf(p) < 1.0e5) {
            float glow = smoothstep(0.80, 1.0, max(color.r, max(color.g, color.b)));
            vec3 fogOver = fogged < 0.999 ? (1.0 - fogged) * params.fog.rgb : vec3(0.0);
            vec3 by = mix(vec3(1.0), form(p), much * (1.0 - 0.7 * glow)) - 1.0;
            // What is dark already hardly gets darker, or a cellar would drown.
            by = mix(max(by, 0.0), by, smoothstep(0.0, 0.22, luma(color)) * 0.75 + 0.25);
            color = clamp(color + by * max(color - fogOver, 0.0), 0.0, 1.0);
        }
        if (params.look.w > 0.0 && much > 0.0 && distanceOf(p) > 1.0e5)
            color = mix(color, clouded(p, color), much);
        most = max(color.r, max(color.g, color.b));
        if (params.extras.z + params.extras.w > 0.5 && much > 0.0) {
            own = true;
            // The shade and the thrown light on the surface itself, then the fog over them again
            // as much as the game laid it (surface_logic.h refogged): far shadows fade as the
            // scene does and never grey the fog.
            if (fogged < 0.999) {
                vec3 surface = unfogged(color, fogged);
                color += fogged * (inLight(p, surface, much) - surface);
            } else {
                color = inLight(p, color, much);
            }
        }
        own = false;
        if (params.look.z > 0.5 && much > 0.0)
            color += fogged * much * (byFire(p, color) - color);
        if (params.look.y > 0.0 && much > 0.0) {
            uint kind = kindAt(p);
            if (kind == 4u || kind == 5u)
                color += fogged * much * (metalWall(p, color, (kind == 4u ? 0.55 : 0.22) * params.look.y) - color);
        }
        if (params.extras.y > 0.5 && much > 0.0)
            color = mix(color, reflected(p, color), much);
        if (params.last.z > 0.5 && much > 0.0) {
            float polish = texelFetch(shine, ivec2(p), 0).r;
            if (polish > 0.02)
                color = params.last.z > 1.5 ? vec3(polish, 0.1, 0.1) : mix(color, mirrored(p, color, polish), much);
        }
        if (params.clock.z > 0.0) {
            float beam = much * sunLeft() * lightAt(shafts, params.clock.z, p).r;
            // The air's glow, as 0.7.0; past Natural the shaft lights what stands in it in its own
            // colour too, rather than a stronger grey haze over it.
            color += (1.0 - color) * vec3(1.0, 0.93, 0.78) * 0.36 * beam;
            color += 0.6 * (params.strength.x - 1.0) * beam * vec3(1.0, 0.93, 0.78) * color * (1.0 - 0.5 * color);
        }
    }
    // Occlusion fades out on bright pixels: a spell's glow and the light it throws are
    // drawn over the scene, and shaded by the walls and floor behind them they showed
    // dark smears across the effect (Dah 2026-12-18, a special move's sandy light).
    if (params.sizes.z > 0.5) {
        float shade = open(p);
        // (As bright as it was drawn: in our own shadow it is no darker an effect.)
        float light = params.sizes.y > 0.5 ? most : 0.0;
        shade = mix(1.0, shade, much);
        // (The occlusion alone starts from white: shown whole.)
        float k = params.sizes.w > 0.5 ? shade : mix(shade, 1.0, smoothstep(0.7, 0.95, light));
        // On the surface alone, under the fog (surface_logic.h darkenedUnderFog).
        color = fogged < 0.999 && params.sizes.w < 0.5 ? color * k + (1.0 - fogged) * params.fog.rgb * (1.0 - k) : color * k;
    }
    if (params.tint.w > 0.5 && params.sizes.w < 0.5 && params.sizes.y > 0.5 && much > 0.0) {
        color = mix(color, min(color * params.tint.rgb, vec3(1.0)), much);
        if (params.mist.x > 0.002)
            color = misted(p, color, much);
    }
    if (params.clock.w > 0.5)
        color = effectsView(int(params.clock.w + 0.5), p, color);
    outColor = vec4(color, 1.0);
}
