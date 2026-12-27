#version 450

// The scene as the sun sees it, depths alone (Rogue Galaxy: added;
// native_meshes.cpp drawSun).
// DQ8_BONES: each vertex is moved by its bones first, as native_mesh.vert moves it.
#ifdef DQ8_BONES
layout(std430, set = 0, binding = 0) readonly buffer Bones { vec4 row[]; } bones;
layout(location = 4) in uvec4 inBone;
layout(location = 5) in vec4 inWeight;
#endif
layout(set = 1, binding = 0) uniform Place {
    mat4 clip;
    vec4 bones; // x: the first row of the draw's palette
} place;
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec2 inUv;
layout(location = 0) out vec2 outUv;

void main() {
    outUv = inUv;
#ifdef DQ8_BONES
    vec3 position = vec3(0.0);
    for (int b = 0; b < 4; ++b) {
        if (inWeight[b] == 0.0)
            continue;
        uint at = uint(place.bones.x) + inBone[b];
        vec4 p = vec4(inPosition, 1.0) * inWeight[b];
        position += bones.row[at].xyz * p.x + bones.row[at + 1u].xyz * p.y + bones.row[at + 2u].xyz * p.z +
                    bones.row[at + 3u].xyz * p.w;
    }
#else
    vec3 position = inPosition;
#endif
    gl_Position = place.clip * vec4(position, 1.0);
}
