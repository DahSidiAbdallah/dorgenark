#version 450

layout(set = 2, binding = 0) uniform sampler2D depth; // the scene's, reversed
layout(set = 3, binding = 0) uniform Pixel {
    vec4 fogColour;
    vec4 far; // a depth d lies far.x / (d - far.y) off
} pixel;
layout(location = 0) in vec4 inColour;
layout(location = 1) in vec2 inOn;
layout(location = 2) in float inFog;
layout(location = 3) in vec4 inSoft;
layout(location = 4) flat in int inWhat;
layout(location = 0) out vec4 outColor;

float noise(vec2 at) {
    vec2 whole = floor(at), f = at - whole;
    f = f * f * (3.0 - 2.0 * f);
    vec4 n;
    for (int i = 0; i < 4; ++i) {
        uvec2 c = uvec2(ivec2(whole) + ivec2(i & 1, i >> 1) + 512);
        uint h = c.x * 0x8da6b343u ^ c.y * 0xd8163841u;
        h ^= h >> 15u;
        h *= 0x2c1b3c6du;
        h ^= h >> 13u;
        n[i] = float(h & 0xFFFFu) / 65535.0;
    }
    return mix(mix(n.x, n.y, f.x), mix(n.z, n.w, f.x), f.y);
}

void main() {
    // The scene's depth is read, not tested against: steam thins out where it meets a wall.
    float there = texelFetch(depth, ivec2(gl_FragCoord.xy), 0).r;
    if (gl_FragCoord.z < there)
        discard;
    float out_ = length(inOn), alpha = inColour.a;
    if (inWhat == 6) {
        float cloud = 0.62 * noise(inOn * 1.7 + inSoft.xy) + 0.38 * noise(inOn * 3.9 + inSoft.yx + 9.3);
        alpha *= (1.0 - smoothstep(0.25, 1.0, out_ + 0.5 * (0.5 - cloud))) * smoothstep(0.12, 0.75, cloud + 0.25 * (1.0 - out_));
        if (there > 0.0 && pixel.far.x != 0.0)
            alpha *= clamp((pixel.far.x / (there - pixel.far.y) - inSoft.z) / max(inSoft.w, 0.5), 0.0, 1.0);
    } else if (inWhat == 7) {
        float core = 1.0 - smoothstep(0.10, 0.24, out_), halo = 1.0 - clamp(out_, 0.0, 1.0);
        alpha *= max(core, 0.42 * halo * halo * halo);
    } else if (inWhat == 8)
        alpha *= (1.0 - smoothstep(0.3, 1.0, abs(inOn.x))) * (1.0 - smoothstep(0.2, 1.0, abs(inOn.y)));
    else if (inWhat == 9)
        alpha *= smoothstep(0.55, 0.80, out_) * (1.0 - smoothstep(0.84, 1.0, out_));
    else
        alpha *= 1.0 - smoothstep(0.35, 1.0, out_);
    vec3 colour = inWhat == 7 ? mix(inColour.rgb, vec3(1.0), 0.75 * (1.0 - smoothstep(0.04, 0.16, out_))) : inColour.rgb;
    outColor = vec4(mix(pixel.fogColour.rgb, colour, clamp(inFog, 0.0, 1.0)), alpha);
}
