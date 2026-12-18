#version 450

// A map's draw in its redrawn look (Rogue Galaxy: added): a window-space draw
// of the native pipeline, placed as native_mesh.vert places it, handed to the
// map code both renderers share (gs_draw.frag, DQ8_MAP_RELIEF).
layout(set = 1, binding = 0) uniform Draw {
    mat4 clip;
    mat4 viewport;
    vec4 target; // x, y: the target's game pixels; w: how far the draw moves
    vec4 fog;
    vec4 depthRow;
    vec4 depthLimit;
} draw;

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec2 inUv; // texels
layout(location = 2) in vec4 inColor;
layout(location = 3) in float inFog;

layout(location = 0) noperspective out vec2 vTexCoord;
layout(location = 1) noperspective out float vQ;
layout(location = 2) noperspective out vec4 vColor;
layout(location = 3) noperspective out float vFog;

void main() {
    vec2 window = inPosition.xy + draw.target.w;
    gl_Position = vec4(window.x * 2.0 / draw.target.x - 1.0, 1.0 - window.y * 2.0 / draw.target.y,
                       dot(draw.depthRow, vec4(inPosition, 1.0)), 1.0);
    vTexCoord = inUv;
    vQ = 1.0;
    vColor = inColor / 255.0;
    vFog = 1.0;
}
