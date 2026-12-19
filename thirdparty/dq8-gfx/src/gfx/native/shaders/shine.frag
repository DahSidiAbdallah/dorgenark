#version 450

// Where the scene's metal and glass lies, over its own depth (Rogue Galaxy: added;
// native_meshes.cpp drawShine, read by scene_finish.frag).
layout(location = 1) noperspective in vec4 inColor;
layout(location = 0) out vec4 outColor;

void main() {
    outColor = vec4(clamp(inColor.a, 0.0, 1.0));
}
