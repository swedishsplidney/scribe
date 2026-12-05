#version 450

layout(location = 0) in vec2 vUV;
layout(location = 1) in vec2 vLocal;
layout(location = 2) in vec4 vColor;
layout(location = 3) flat in vec4 vShape;

layout(set = 0, binding = 0) uniform sampler2D uAtlas;

layout(location = 0) out vec4 outColor;

float sdRoundRect(vec2 p, vec2 halfSize, float r) {
    vec2 q = abs(p) - halfSize + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

void main() {
    int kind = int(vShape.w + 0.5);
    float a = 1.0;

    if (kind == 1) {
        // rounded rect
        float d = sdRoundRect(vLocal, vShape.xy, vShape.z);
        a = clamp(0.5 - d, 0.0, 1.0);
    } else if (kind == 2) {
        // glyph
        a = texture(uAtlas, vUV).r;
    }

    outColor = vec4(vColor.rgb, vColor.a * a);
}