#version 450

// Leaves the holes of leaves, fences and nets open to the sun.
layout(set = 2, binding = 0) uniform sampler2D image;
layout(set = 2, binding = 1) uniform sampler2D palette;
layout(set = 3, binding = 0) uniform Cut {
    vec4 size;
    uvec4 mode;
} cut;
layout(location = 0) in vec2 inUv;

void main() {
    if (cut.mode.x == 0u)
        return;
    vec2 texel = inUv * cut.size.xy;
    ivec2 size = textureSize(image, 0);
    ivec2 at = ivec2(mod(floor(texel * vec2(size) / cut.size.zw), vec2(size)));
    vec4 c = texelFetch(image, at, 0);
    if (cut.mode.x == 2u)
        c = texelFetch(palette, ivec2(min(int(c.r * 255.0 + 0.5), int(cut.mode.y) - 1), 0), 0);
    if (cut.mode.z != 0u ? c.rgb == vec3(0.0) : c.a < 0.25)
        discard;
}
