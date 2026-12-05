#version 450

layout(location = 0) in vec2 inPos;    // px
layout(location = 1) in vec2 inUV;     // atlas coords
layout(location = 2) in vec2 inLocal;  // px from rect center
layout(location = 3) in vec4 inColor;
layout(location = 4) in vec4 inShape;  // halfW, halfH, radius, kind

layout(push_constant) uniform PC {
    vec2 screenSize;
} pc;

layout(location = 0) out vec2 vUV;
layout(location = 1) out vec2 vLocal;
layout(location = 2) out vec4 vColor;
layout(location = 3) flat out vec4 vShape;

void main() {
    // pixel space
    vec2 ndc = inPos / pc.screenSize * 2.0 - 1.0;
    gl_Position = vec4(ndc, 0.0, 1.0);

    vUV    = inUV;
    vLocal = inLocal;
    vColor = inColor;
    vShape = inShape;
}
