#version 450

// The grass's pixels: the scene's colour, or with DQ8_SURFACE what the surface pass wants of it
// (surface_logic.h): lit and shaded as the ground it stands on, by the ground's own normal.
layout(set = 3, binding = 0) uniform Pixel {
    vec4 fogColour; // rgb; w: 1 with fog
    vec4 flags;     // x: the surface's
} pixel;
layout(location = 0) in vec3 inColour;
layout(location = 1) flat in vec3 inNormal;
layout(location = 2) in float inFog;
layout(location = 3) in vec4 inLeaf; // grass.vert
layout(location = 0) out vec4 outColor;
#ifdef DQ8_SURFACE
layout(location = 1) out vec4 outDetail;
#endif

// Ivy: a leaf of three points, cut out of the four-sided one it is drawn as; and its veins, light
// from the stalk to each point, and its edge a little darker.
float leafShade() {
    float x = abs(inLeaf.x), y = inLeaf.y;
    float along = y > 0.42 ? (y - 0.42) / 0.58 : (0.42 - y) / 0.42; // from its widest place
    float out_ = x + along, turn = along / max(out_, 1.0e-4), bay = 4.0 * turn * (1.0 - turn);
    float edge = 1.0 - inLeaf.z * (y > 0.42 ? 0.34 * bay * bay : 0.13 * bay);
    if (out_ > edge)
        discard;
    float middle = smoothstep(0.10, 0.02, x), side = smoothstep(0.09, 0.02, abs(y - 0.08 - 0.36 * x));
    float rim = smoothstep(edge - 0.22, edge, out_);
    return 1.0 + inLeaf.w * (0.30 * max(middle, 0.7 * side) - 0.20 * rim);
}

// A broad leaf of a plant on the ground: narrow at its stalk, widest in its lower half, one side in more
// light than the other; and near by its veins.
float broadShade() {
    float x = inLeaf.x, y = clamp(inLeaf.y, 0.0, 1.0), cut = clamp(-1.0 - inLeaf.z, 0.0, 1.0);
    float wide = mix(1.0, 0.10 + 0.78 * pow(max(sin(3.1415927 * pow(y, 0.75)), 0.0), 0.8), cut);
    if (abs(x) > wide)
        discard;
    float middle = 1.0 - smoothstep(0.03, 0.09, abs(x)), side = abs(fract((y - 0.35 * abs(x)) * 7.0) - 0.5);
    float rim = smoothstep(wide - 0.22, wide, abs(x));
    return mix(0.90, 1.10, smoothstep(-0.08, 0.08, x)) + inLeaf.w * (0.26 * middle * (1.0 - 0.6 * y) + 0.10 * smoothstep(0.38, 0.5, side) - 0.16 * rim);
}

void main() {
    float shade = inLeaf.z < -0.5 ? broadShade() : inLeaf.z + inLeaf.w > 0.0 ? leafShade() : 1.0;
    float fog = pixel.fogColour.w > 0.5 ? clamp(inFog, 0.0, 1.0) : 1.0;
#ifdef DQ8_SURFACE
    vec3 n = inNormal / (abs(inNormal.x) + abs(inNormal.y) + abs(inNormal.z));
    if (n.z < 0.0)
        n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    outColor = vec4(n.xy * 0.5 + 0.5, fog, pixel.flags.x / 255.0);
    outDetail = vec4(128.0 / 255.0, 0.0, 0.0, 1.0); // no Surface Detail on it
#else
    outColor = vec4(mix(pixel.fogColour.rgb, min(inColour * shade, vec3(1.0)), fog), 1.0);
#endif
}
