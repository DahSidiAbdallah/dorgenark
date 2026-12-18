#version 450

// The scene as the sun sees it, depths alone (Rogue Galaxy: added;
// native_meshes.cpp drawSun).
layout(set = 1, binding = 0) uniform Place { mat4 clip; } place;
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec2 inUv;
layout(location = 0) out vec2 outUv;

void main() {
    outUv = inUv;
    gl_Position = place.clip * vec4(inPosition, 1.0);
}
