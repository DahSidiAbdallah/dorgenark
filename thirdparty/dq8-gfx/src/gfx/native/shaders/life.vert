#version 450

// Birds, butterflies and motes (Rogue Galaxy: added; native_life.cpp, life_logic.h), and what each
// region has of its own (living_logic.h): a few triangles each, made here.
layout(set = 1, binding = 0) uniform Life {
    mat4 clip;
    mat4 viewport;
    vec4 target;   // as native_mesh.vert's
    vec4 depthRow;
    vec4 fog;
    vec4 eye;      // w: host pixels to a unit, one unit away
    vec4 right;    // the view's; w: 1 with fog
    vec4 down;
} life;
layout(location = 0) in vec4 inAt;     // w: half its span
layout(location = 1) in vec4 inWay;    // xy: its way; z: the wings; w: how much of it is here
layout(location = 2) in vec4 inColour; // a: what it is
layout(location = 0) out vec4 outColour;
layout(location = 1) out vec2 outOn;   // over a mote: -1 to 1; else 0
layout(location = 2) out float outFog;
layout(location = 3) out vec4 outSoft; // xy: a puff's own bit of the noise; z: how far off it is; w: how deep
layout(location = 4) flat out int outWhat;

// Along its span, along its way, and how much of the wing's beat a corner takes.
const vec3 kBird[12] = vec3[12](vec3(0.0, 0.30, 0.0), vec3(0.45, 0.22, 0.5), vec3(0.0, -0.10, 0.0),
                                vec3(0.45, 0.22, 0.5), vec3(1.0, -0.12, 1.0), vec3(0.0, -0.10, 0.0),
                                vec3(0.0, 0.42, 0.0), vec3(0.06, 0.0, 0.0), vec3(0.0, -0.45, 0.0),
                                vec3(0.0, -0.45, 0.0), vec3(0.06, 0.0, 0.0), vec3(0.0, 0.42, 0.0));
const vec3 kButterfly[12] = vec3[12](vec3(0.0, 0.15, 0.0), vec3(0.95, 0.75, 1.0), vec3(1.0, 0.10, 1.0),
                                     vec3(0.0, 0.15, 0.0), vec3(1.0, 0.10, 1.0), vec3(0.0, -0.15, 0.0),
                                     vec3(0.0, 0.0, 0.0), vec3(0.85, -0.05, 0.9), vec3(0.6, -0.75, 0.7),
                                     vec3(0.0, 0.0, 0.0), vec3(0.6, -0.75, 0.7), vec3(0.0, -0.25, 0.0));
const vec2 kSquare[6] = vec2[6](vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(-1.0, 1.0), vec2(-1.0, 1.0), vec2(1.0, -1.0), vec2(1.0, 1.0));
// From the side: ahead and up. A bird on the ground: its body, head and beak (from 6 to 14), tail, legs.
const vec2 kPerched[24] = vec2[24](vec2(-0.70, 0.25), vec2(0.10, 0.85), vec2(0.60, 0.55), vec2(-0.70, 0.25), vec2(0.60, 0.55), vec2(0.25, 0.05),
                                   vec2(0.24, 0.74), vec2(0.60, 1.22), vec2(0.84, 1.00), vec2(0.24, 0.74), vec2(0.84, 1.00), vec2(0.62, 0.50),
                                   vec2(0.82, 1.05), vec2(1.08, 0.95), vec2(0.80, 0.93), vec2(-0.60, 0.35), vec2(-1.25, 0.12), vec2(-0.60, 0.18),
                                   vec2(0.00, 0.15), vec2(0.05, -0.15), vec2(0.10, 0.15), vec2(0.20, 0.15), vec2(0.25, -0.15), vec2(0.30, 0.15));
const vec2 kFish[12] = vec2[12](vec2(-0.70, 0.0), vec2(0.0, 0.30), vec2(1.0, 0.0), vec2(-0.70, 0.0), vec2(1.0, 0.0), vec2(0.0, -0.28),
                                vec2(-0.60, 0.0), vec2(-1.15, 0.36), vec2(-1.10, -0.32), vec2(0.0, 0.26), vec2(-0.32, 0.52), vec2(-0.36, 0.16));
// From above: ahead and aside. A lizard or a rat: body, head, tail (from 9 to 11), feet.
const vec2 kScurrier[24] = vec2[24](vec2(-0.55, 0.0), vec2(0.0, 0.20), vec2(0.55, 0.0), vec2(-0.55, 0.0), vec2(0.55, 0.0), vec2(0.0, -0.20),
                                    vec2(0.45, 0.15), vec2(0.95, 0.0), vec2(0.45, -0.15), vec2(-0.45, 0.08), vec2(-1.60, 0.0), vec2(-0.45, -0.08),
                                    vec2(0.22, 0.10), vec2(0.42, 0.42), vec2(0.32, 0.08), vec2(0.22, -0.10), vec2(0.42, -0.42), vec2(0.32, -0.08),
                                    vec2(-0.32, 0.08), vec2(-0.42, 0.40), vec2(-0.22, 0.10), vec2(-0.32, -0.08), vec2(-0.42, -0.40), vec2(-0.22, -0.10));
// A dragonfly's: body, then its four wings.
const vec2 kDragonfly[18] = vec2[18](vec2(0.45, 0.07), vec2(-1.10, 0.0), vec2(0.45, -0.07), vec2(0.30, 0.0), vec2(0.42, 1.0), vec2(0.18, 0.98),
                                     vec2(0.30, 0.0), vec2(0.42, -1.0), vec2(0.18, -0.98), vec2(0.10, 0.0), vec2(0.02, 0.92), vec2(-0.20, 0.86),
                                     vec2(0.10, 0.0), vec2(0.02, -0.92), vec2(-0.20, -0.86), vec2(0.45, 0.07), vec2(0.45, -0.07), vec2(0.60, 0.0));

void main() {
    int what = int(inColour.a * 255.0 + 0.5);
    float far = distance(inAt.xyz, life.eye.xyz), pixel = far / max(life.eye.w, 1.0);
    vec3 place = inAt.xyz, colour = inColour.rgb;
    float strength = inWay.w;
    vec2 on = gl_VertexIndex < 6 ? kSquare[gl_VertexIndex] : vec2(0.0);
    vec3 ahead = vec3(inWay.x, 0.0, inWay.y), across = vec3(-inWay.y, 0.0, inWay.x);
    outOn = vec2(0.0);
    outSoft = vec4(0.0);
    if (what == 3 || what == 4)
        strength *= smoothstep(90.0, 220.0, far); // not across the camera's face
    if (what == 4) {
        // A streak along the wind.
        float size = max(inAt.w, 0.8 * pixel);
        strength *= clamp(inAt.w / size, 0.2, 1.0);
        place += vec3(inWay.x, 0.0, inWay.y) * on.x * size * 14.0 + life.down.xyz * on.y * size;
        outOn = on;
    } else if (what == 3) {
        // A leaf, rolling about its own length as it falls.
        const vec2 kLeaf[6] = vec2[6](vec2(-1.0, 0.0), vec2(0.0, 0.5), vec2(1.0, 0.0), vec2(1.0, 0.0), vec2(0.0, -0.5), vec2(-1.0, 0.0));
        on = gl_VertexIndex < 6 ? kLeaf[gl_VertexIndex] : vec2(1.0, 0.0);
        float size = max(0.75 * inAt.w, 1.6 * pixel);
        ahead = normalize(vec3(inWay.x, 0.5 * inWay.z, inWay.y));
        across = normalize(vec3(-inWay.y, inWay.z, inWay.x));
        place += (ahead * on.x + across * on.y) * size;
    } else if (what == 2 || what == 5) {
        // Never smaller than the screen shows, but fainter for it.
        float size = max(inAt.w, 1.1 * pixel);
        strength *= clamp(inAt.w / size, 0.25, 1.0);
        place += (life.right.xyz * on.x + life.down.xyz * on.y) * size;
        outOn = on;
    } else if (what == 6) {
        // Steam and dust: turning slowly, never in the camera's face.
        strength *= smoothstep(18.0, 80.0, far);
        float turn = inWay.x * 6.2831853 + inWay.z;
        vec2 to = vec2(on.x * cos(turn) - on.y * sin(turn), on.x * sin(turn) + on.y * cos(turn));
        place += (life.right.xyz * to.x + life.down.xyz * to.y) * inAt.w;
        outOn = on;
        outSoft = vec4(inWay.xy * 57.0, 0.0, inAt.w * 0.6);
    } else if (what == 7) {
        // A light by itself: its middle, and the glow about it.
        float size = max(inAt.w, 1.0 * pixel);
        strength *= clamp(inAt.w / size, 0.3, 1.0);
        place += (life.right.xyz * on.x + life.down.xyz * on.y) * size * 5.0;
        outOn = on;
    } else if (what == 8) {
        // A falling drop or grain, a streak straight down.
        float size = max(inAt.w, 0.8 * pixel);
        strength *= clamp(inAt.w / size, 0.25, 1.0);
        place += life.right.xyz * on.x * size + vec3(0.0, on.y * inWay.z, 0.0);
        outOn = vec2(on.x, on.y);
    } else if (what == 9) {
        place += vec3(on.x, 0.0, on.y) * inAt.w;
        outOn = on;
    } else if (what == 10 || what == 12) {
        // Seen from the side whichever way the camera looks: it is small, and flat from the front it was gone.
        vec2 shape = what == 12 ? kPerched[gl_VertexIndex] : gl_VertexIndex < 12 ? kFish[gl_VertexIndex] : vec2(0.0);
        // (The neck's foot stays on the body, or the head comes off it.)
        if (what == 12 && gl_VertexIndex >= 6 && gl_VertexIndex < 15 && shape.y > 0.8)
            shape += vec2(0.22, -0.75) * inWay.z;
        if (what == 10)
            shape = vec2(shape.x * cos(inWay.z) - shape.y * sin(inWay.z), shape.x * sin(inWay.z) + shape.y * cos(inWay.z));
        vec3 side = normalize(vec3(life.right.x, 0.0, life.right.z) + vec3(1.0e-4, 0.0, 0.0));
        float facing = dot(side, ahead);
        side *= facing < 0.0 ? -1.0 : 1.0;
        side = normalize(mix(side, ahead, 0.6));
        place += (side * shape.x + vec3(0.0, shape.y, 0.0)) * max(inAt.w, 1.5 * pixel);
        if (what == 12)
            colour *= gl_VertexIndex >= 18 ? vec3(0.9, 0.5, 0.4) : vec3(0.72 + 0.35 * shape.y);
        else
            colour *= 0.85 + 0.6 * shape.y;
    } else if (what == 11) {
        vec2 shape = kScurrier[gl_VertexIndex];
        shape.y += inWay.z * 0.35 * shape.x * shape.x * (shape.x < 0.0 ? 1.0 : -0.4);
        place += (ahead * shape.x + across * shape.y) * max(inAt.w, 1.5 * pixel) + vec3(0.0, gl_VertexIndex < 9 ? 0.12 * inAt.w : 0.0, 0.0);
    } else if (what == 13) {
        vec2 shape = gl_VertexIndex < 18 ? kDragonfly[gl_VertexIndex] : vec2(0.0);
        bool wing = gl_VertexIndex >= 3 && gl_VertexIndex < 15;
        place += (ahead * shape.x + across * shape.y + vec3(0.0, wing ? inWay.z * abs(shape.y) : 0.0, 0.0)) * max(inAt.w, 1.5 * pixel);
        if (wing) {
            colour = mix(colour, vec3(max(colour.r, max(colour.g, colour.b))), 0.7);
            strength *= 0.45;
        }
    } else {
        int corner = gl_VertexIndex % 12;
        vec3 shape = what == 0 ? kBird[corner] : kButterfly[corner];
        float side = gl_VertexIndex < 12 ? 1.0 : -1.0;
        float size = max(inAt.w, 2.0 * pixel), up = inWay.z * shape.z;
        place += size * (across * side * shape.x * sqrt(max(1.0 - up * up, 0.05)) + ahead * shape.y + vec3(0.0, up * shape.x, 0.0));
    }
    outColour = vec4(colour * (what == 1 ? 0.82 + 0.18 * inWay.z : 1.0), strength);
    outWhat = what;
    vec4 clip = life.clip * vec4(place, 1.0);
    vec4 window = life.viewport * clip;
    outFog = life.right.w > 0.5 ? clamp(life.fog.x + life.fog.w * clip.w, life.fog.z, life.fog.y) / 255.0 : 1.0;
    outSoft.z = clip.w;
    float depth = dot(life.depthRow, vec4(place, 1.0));
    window.xy += life.target.w * window.w;
    gl_Position = vec4(window.x * 2.0 / life.target.x - window.w, window.w - window.y * 2.0 / life.target.y, depth, clip.w);
}
