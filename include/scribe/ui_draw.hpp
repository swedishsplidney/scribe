#pragma once

#include "scribe/ui_vertex.hpp"
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <vector>

namespace scribe {

    inline void pushQuadColors(std::vector<UIVertex>& v, std::vector<UIIndex>& idx,
                               glm::vec2 pos, glm::vec2 size,
                               const glm::vec4& cTL, const glm::vec4& cTR,
                               const glm::vec4& cBR, const glm::vec4& cBL,
                               float radius = 0.0f) {
        const UIIndex base = static_cast<UIIndex>(v.size());
        const glm::vec2 half = size * 0.5f;
        const PrimKind kind = radius > 0.0f ? PrimKind::RoundRect : PrimKind::Solid;
        const glm::vec4 shape{half.x, half.y, radius, static_cast<float>(kind)};

        auto vert = [&](glm::vec2 corner, const glm::vec4& c) {
            return UIVertex{.pos = pos + corner, .uv = {0.0f, 0.0f},
                            .local = corner - half, .color = c, .shape = shape};
        };

        v.push_back(vert({0.0f,   0.0f},   cTL));
        v.push_back(vert({size.x, 0.0f},   cTR));
        v.push_back(vert({size.x, size.y}, cBR));
        v.push_back(vert({0.0f,   size.y}, cBL));

        idx.insert(idx.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }

    inline void pushQuad(std::vector<UIVertex>& v, std::vector<UIIndex>& idx,
                         glm::vec2 pos, glm::vec2 size, const glm::vec4& color,
                         float radius = 0.0f) {
        pushQuadColors(v, idx, pos, size, color, color, color, color, radius);
    }

}