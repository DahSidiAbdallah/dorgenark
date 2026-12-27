#version 450

// Motion Blur (Rogue Galaxy: added; sdlgpu_backend.cpp blurMoving): the finished picture, each
// pixel smeared back along the way it came since the last frame as the camera turned and moved.
// People keep sharp, as the eye follows them, and do not smear into what is behind them.
layout(set = 2, binding = 0) uniform sampler2D frame; // a copy of it, linear
layout(set = 2, binding = 1) uniform sampler2D depth;
layout(set = 2, binding = 2) uniform sampler2D surface; // native_meshes.cpp drawSurface
layout(set = 3, binding = 0) uniform Params {
    vec4 projection; // as in scene_ao.frag
    vec4 centre;     // z: the depth's highest; w: frame pixels to a GS pixel
    vec4 bounds;     // in the frame's pixels
    vec4 much;       // x: times the way; y: the farthest, in pixels
    vec4 now[3];     // the view's right, down and ahead in the world; w: where it looks from
    vec4 before[3];  // the same a frame ago
} params;
layout(location = 0) out vec4 outColor;

float distanceOf(vec2 p) {
    float z = texelFetch(depth, ivec2(clamp(p, params.bounds.xy + 0.5, params.bounds.zw - 0.5)), 0).r * params.centre.z, over = z - params.projection.x;
    return z < 1.0 || over * params.projection.y <= 0.0 ? 1.0e6 : params.projection.y / over;
}
bool person(vec2 p) {
    uint flags = uint(texelFetch(surface, ivec2(clamp(p, params.bounds.xy + 0.5, params.bounds.zw - 0.5)), 0).a * 255.0 + 0.5);
    return (flags & 1u) != 0u && ((flags >> 4u) & 15u) == 7u;
}

void main() {
    vec2 p = gl_FragCoord.xy;
    if (person(p))
        discard;
    float w = distanceOf(p);
    vec2 on = (p / params.centre.w - params.centre.xy) / params.projection.zw;
    vec3 way = params.now[0].xyz * on.x + params.now[1].xyz * on.y + params.now[2].xyz;
    vec3 place = way * w + vec3(params.now[0].w - params.before[0].w, params.now[1].w - params.before[1].w, params.now[2].w - params.before[2].w);
    vec3 was = vec3(dot(place, params.before[0].xyz), dot(place, params.before[1].xyz), dot(place, params.before[2].xyz));
    if (was.z < 1.0)
        discard;
    vec2 go = ((was.xy / was.z * params.projection.zw + params.centre.xy) * params.centre.w - p) * params.much.x;
    float far = length(go);
    if (far < 0.75)
        discard;
    go *= min(params.much.y / far, 1.0);
    far = min(far, params.much.y);
    int taps = int(clamp(far * 0.5, 3.0, 9.0));
    vec2 size = vec2(textureSize(frame, 0));
    vec3 sum = texelFetch(frame, ivec2(p), 0).rgb;
    float count = 1.0;
    // To both sides of where it is, so nothing moves from its place.
    for (int i = 0; i < taps; ++i) {
        vec2 q = p + go * ((float(i) + 0.5) / float(taps) - 0.5);
        if (any(lessThan(q, params.bounds.xy)) || any(greaterThan(q, params.bounds.zw)) || person(q))
            continue;
        sum += textureLod(frame, q / size, 0.0).rgb;
        count += 1.0;
    }
    outColor = vec4(sum / count, 1.0);
}
