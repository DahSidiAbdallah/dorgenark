#version 450

// The grass (Rogue Galaxy: added; native_grass.cpp, grass_logic.h): one instance is a clump of a
// few blades, made here from nothing but its number; no texture. Drawn with the scene and once
// more in the surface pass, by the same sums, so the depths agree to the bit.
invariant gl_Position;

layout(set = 1, binding = 0) uniform Grass {
    mat4 clip;     // world x view x projection
    mat4 viewport;
    vec4 target;   // as native_mesh.vert's
    vec4 depthRow;
    vec4 fog;
    vec4 eye;    // xyz; w: seconds
    vec4 shape;  // x: a blade's height; y: how many of the clumps stand; z: how far they reach; w: the wind
    vec4 tint;   // rgb: how the place's light has changed since; w: host pixels to a unit, one unit away
    vec4 wind;   // xy: its way; z: how many stand in it; w: 1 the clumps' last blades too
    vec4 side;   // xyz: the view's right
    vec4 standing[16]; // the feet; w: how far round them it bends
} grass;

layout(location = 0) in vec3 inAt;
layout(location = 1) in vec4 inColour; // a: how tall
layout(location = 2) in vec4 inSeed;   // rank, way, beat
layout(location = 3) in vec4 inNormal;

layout(location = 0) out vec3 outColour;
layout(location = 1) flat out vec3 outNormal;
layout(location = 2) out float outFog;
layout(location = 3) out vec4 outLeaf; // where on a leaf: across, along; z: how deep its outline is cut, w: how clear its veins are; both 0 far off

// A blade: across and up. A quad, and a tip on it.
const vec2 kBlade[9] = vec2[9](vec2(-1.0, 0.0), vec2(1.0, 0.0), vec2(-0.72, 0.55),
                               vec2(-0.72, 0.55), vec2(1.0, 0.0), vec2(0.72, 0.55),
                               vec2(-0.72, 0.55), vec2(0.72, 0.55), vec2(0.0, 1.0));

// A place in the world onto the picture, as native_mesh.vert has it.
void onScreen(vec3 place) {
    vec4 clip = grass.clip * vec4(place, 1.0);
    vec4 window = grass.viewport * clip;
    outFog = clamp(grass.fog.x + grass.fog.w * clip.w, grass.fog.z, grass.fog.y) / 255.0;
    float depth = dot(grass.depthRow, vec4(place, 1.0));
    window.xy += grass.target.w * window.w;
    gl_Position = vec4(window.x * 2.0 / grass.target.x - window.w, window.w - window.y * 2.0 / grass.target.y, depth, clip.w);
}

// A leaf in two halves along its middle, each its own shade: across, along, which half.
const vec3 kLeaf[9] = vec3[9](vec3(0.0, 0.0, -1.0), vec3(-1.0, 0.42, -1.0), vec3(0.0, 1.0, -1.0),
                              vec3(0.0, 0.0, 1.0), vec3(0.0, 1.0, 1.0), vec3(1.0, 0.42, 1.0),
                              vec3(0.0, 1.0, 0.0), vec3(0.0, 1.0, 0.0), vec3(0.0, 1.0, 0.0));

// Leaves on a wall, and vines hanging down it.
void climbing(int kind, int blade, vec2 corner, float far, float reach, float grown) {
    vec3 n = normalize(inNormal.xyz);
    n = dot(grass.eye.xyz - inAt, n) < 0.0 ? -n : n; // the side it is seen from
    vec3 along = normalize(cross(vec3(0.0, 1.0, 0.0), n) + vec3(1.0e-4, 0.0, 0.0)), upward = cross(n, along);
    float unlike = fract(inSeed.y * 7.0 + float(blade) * 0.618034), other = fract(inSeed.y * 13.0 + float(blade) * 0.754877);
    float t = grass.eye.w, pixel = far / max(grass.tint.w, 1.0), close = 1.0 - smoothstep(250.0, 650.0, far);
    float beat = grass.shape.w * close * sin(t * 2.9 + 6.2831853 * unlike + dot(inAt.xz, vec2(0.05)));
    float gust = grass.shape.w * (0.5 + 0.5 * sin(dot(inAt.xz, grass.wind.xy) * 0.011 - t * 1.30));
    vec3 leaf = kLeaf[gl_VertexIndex % 9], root, down;
    float size = 4.2 + 2.8 * other, light;
    if (kind == 2) {
        float turn = 6.2831853 * inSeed.y + 2.3999632 * float(blade), out_ = 0.8 + 4.6 * unlike;
        root = inAt + (along * cos(turn) + upward * sin(turn)) * out_ + n * (0.3 + 1.6 * other);
        down = normalize(-upward + along * (unlike * 1.8 - 0.9) + n * (0.45 + 0.10 * beat));
        size *= inColour.a;
        light = 0.66 + 0.48 * unlike;
    } else {
        // Hangs free from its top on: the farther down, the more it swings, one piece as the next.
        float past = blade == 0 ? corner.y * 8.0 : 1.0 + 1.8 * float(blade - 1), below = inColour.a * 64.0 + past;
        float swing = below * below * 0.0009;
        root = inAt - vec3(0.0, past, 0.0) + n * (0.9 + 0.35 * swing * (1.0 + gust)) + along * swing * (0.5 * gust + 0.25 * sin(t * 1.1 + dot(inAt.xz, vec2(0.09))));
        down = normalize(-upward * 0.7 + along * ((blade & 1) == 0 ? 0.9 : -0.9) + n * (0.5 + 0.12 * beat));
        size *= inSeed.z > 0.5 ? mix(0.80, 0.45, past * 0.125) : 0.80;
        light = 0.80 + 0.50 * other;
    }
    size *= mix(1.0, 1.5, smoothstep(200.0, reach, far)) * grown;
    vec3 place;
    if (kind == 3 && blade == 0) {
        place = root + grass.side.xyz * corner.x * max(0.16, 0.5 * pixel) * grown;
        light = 0.55;
    } else {
        float half_ = max(0.40 * size, 0.6 * pixel * smoothstep(0.0, 0.25, grown));
        vec3 across = normalize(cross(down, n));
        // Its middle stands off the wall and its sides fall back.
        place = root + down * leaf.y * size + across * leaf.x * half_ + n * (0.22 * size * leaf.y * (1.0 - leaf.y) * 4.0 * (1.0 - 0.6 * abs(leaf.x)));
        light *= (1.0 + 0.15 * leaf.z) * mix(0.76, 1.10, leaf.y);
        float seen = size / max(pixel, 1.0e-3);
        outLeaf = vec4(leaf.xy, smoothstep(7.0, 18.0, seen), smoothstep(12.0, 34.0, seen));
    }
    // These leaves stay some pixels wide farther off than blades do, and so does what tells them apart.
    light = mix(1.0, light, 1.0 - 0.6 * smoothstep(400.0, 1000.0, far));
    // Its colour is the wall's own light: on bare stone that is grey, and a leaf is not.
    vec3 colour = inColour.rgb * grass.tint.rgb;
    float grey = dot(colour, vec3(0.299, 0.587, 0.114));
    colour = mix(colour, grey * mix(vec3(0.62, 1.16, 0.42), vec3(0.84, 1.10, 0.36), other), 0.55);
    outColour = clamp(colour * light, 0.0, 1.0);
    outNormal = n;
    onScreen(place);
}

void main() {
    outLeaf = vec4(0.0);
    int blade = gl_VertexIndex / 9;
    vec2 corner = kBlade[gl_VertexIndex % 9];
    float far = distance(inAt, grass.eye.xyz), reach = grass.shape.z;
    // Fewer the farther (grass_logic.h grassThere), each growing in and out, none popping.
    float there = grass.shape.y * (1.0 - 0.65 * smoothstep(200.0, reach, far));
    float grown = smoothstep(0.0, 0.12, 1.12 * there - inSeed.x);
    grown *= 1.0 - smoothstep(0.70 * reach, 0.97 * reach, far);
    int kind = int(inSeed.w * 255.0 + 0.5); // grass_logic.h PlantKind
    // Not in the camera's face.
    grown *= smoothstep(14.0, 45.0, far);
    if (blade >= 3)
        grown *= 1.0 - smoothstep(220.0, 290.0, far);
    if (kind >= 2) {
        grown *= smoothstep(40.0, 110.0, far); // larger than a blade, and at the height of the eye
        // Not from behind a wall the game shows from its front alone: the leaves hung in the air there.
        if (inNormal.w > 0.5)
            grown *= smoothstep(0.0, 0.06, dot(normalize(inNormal.xyz), grass.eye.xyz - inAt) / max(far, 1.0));
        climbing(kind, blade, corner, far, reach, grown);
        return;
    }
    // Not on a ledge over the camera: the game leaves out ground seen from below, and its grass hung in the air.
    if (inAt.y > grass.eye.y + 4.0)
        grown *= mix(smoothstep(-12.0, -4.0, dot(normalize(inNormal.xyz), grass.eye.xyz - inAt)), 1.0, smoothstep(400.0, 600.0, far));
    float turn = 6.2831853 * inSeed.y + 2.3999632 * float(blade);
    vec2 way = vec2(cos(turn), sin(turn));
    float unlike = fract(inSeed.z * 7.0 + float(blade) * 0.618034);
    float height = grass.shape.x * inColour.a * (0.65 + 0.5 * unlike) * grown;
    bool broad = kind == 1;
    if (broad) // its outline is cut in grass.frag: a leaf of three triangles was a star of paper
        height *= 1.10;

    vec3 root = inAt;
    root.xz += way * (broad ? 0.4 : 1.2 + 2.6 * unlike);
    // On its slope, not over it.
    root.y -= dot(inNormal.xz, root.xz - inAt.xz) / max(inNormal.y, 0.5);

    // How it leans, in heights: by itself, in gusts that travel, and out from under feet.
    vec2 lean = way * (broad ? 0.75 + 0.35 * unlike : 0.18 + 0.22 * unlike);
    float t = grass.eye.w, run = dot(inAt.xz, grass.wind.xy);
    float gust = 0.5 + 0.5 * sin(run * 0.011 - t * 1.30 + 1.5 * sin(dot(inAt.xz, vec2(-grass.wind.y, grass.wind.x)) * 0.006));
    float flutter = sin(t * 3.70 + 6.2831853 * inSeed.z + run * 0.05);
    // Far off the flutter is less than a pixel, and only blinks.
    lean += grass.wind.xy * grass.shape.w * (0.38 * gust * gust + 0.05 * flutter * (1.0 - smoothstep(200.0, 450.0, far)));
    float flat_ = 0.0;
    for (int i = 0; i < int(grass.wind.z); ++i) {
        vec4 s = grass.standing[i];
        vec2 off = root.xz - s.xz;
        if (abs(root.y - s.y) > 30.0)
            continue;
        float near = 1.0 - smoothstep(0.35 * s.w, s.w + 5.0, length(off));
        lean += normalize(off + vec2(1.0e-3)) * near * 1.1;
        flat_ = max(flat_, near);
    }
    height *= 1.0 - 0.45 * flat_;
    float bent = min(dot(lean, lean), 1.4);
    float up = corner.y;
    vec3 place = root;
    if (broad) { // up and over, its tip hanging
        place.xz += lean * height * up * (0.62 + 0.30 * up);
        place.y += height * up * (1.12 - 0.72 * up) * (1.0 - 0.18 * bent);
    } else {
        place.xz += lean * height * up * up;
        place.y += height * up * (1.0 - 0.32 * bent * up);
    }
    // Never thinner than the screen shows: under a pixel wide a blade is there in one frame and
    // gone in the next. Wider as fewer stand, so as much ground is covered.
    float pixel = far / max(grass.tint.w, 1.0);
    float half_ = max(0.40 * mix(1.0, 1.9, smoothstep(200.0, reach, far)), 0.75 * pixel) * smoothstep(0.0, 0.25, grown);
    if (broad) {
        // Lying across its own way, tilted a little to one side or the other.
        float wide = (0.17 + 0.05 * unlike) * height;
        place.xz += vec2(-way.y, way.x) * corner.x * wide;
        place.y += corner.x * (unlike - 0.5) * 0.7 * wide;
        half_ = 0.5 * pixel * smoothstep(0.0, 0.25, grown);
    }
    place += grass.side.xyz * corner.x * half_;

    // The ground's own colour, darker at the root and lighter at the tip; far off just the ground's,
    // or the field would shimmer.
    float close = 1.0 - smoothstep(250.0, 650.0, far);
    float light = mix(1.03, mix(0.80, 1.28, up) * (0.92 + 0.16 * unlike), close);
    if (broad)
        outLeaf = vec4(corner, -1.0 - smoothstep(5.0, 14.0, height / max(pixel, 1.0e-3)), smoothstep(14.0, 45.0, height / max(pixel, 1.0e-3)));
    vec3 colour = inColour.rgb * grass.tint.rgb;
    if (broad) {
        light = mix(1.03, mix(0.58, 1.12, up) * (0.86 + 0.28 * unlike), close);
        float grey = dot(colour, vec3(0.299, 0.587, 0.114));
        colour = mix(colour, grey * vec3(0.66, 1.18, 0.46), 0.45 * close); // greener than the ground it stands on
    }
    outColour = clamp(colour * light, 0.0, 1.0);
    outNormal = normalize(inNormal.xyz);
    onScreen(place);
}
