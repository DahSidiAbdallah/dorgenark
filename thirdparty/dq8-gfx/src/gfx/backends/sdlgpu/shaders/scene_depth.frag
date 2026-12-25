#version 450

// The scene's depth at the size of the pass that reads it (Rogue Galaxy: added): the occlusion and
// the light look at places all about each pixel, and going to and fro over the whole depth at 5x
// cost them more than their sums. Each pixel here is the depth that pass would have read there.
layout(set = 2, binding = 0) uniform sampler2D source;
layout(set = 3, binding = 0) uniform Params {
    vec4 by; // x: the depth's pixels to one here
} params;
layout(location = 0) out float outDepth;

void main() { outDepth = texelFetch(source, ivec2(gl_FragCoord.xy * params.by.x), 0).r; }
