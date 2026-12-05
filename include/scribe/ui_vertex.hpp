#pragma once
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <cstdint>

using UIIndex = uint32_t;

namespace scribe {

    enum class PrimKind : uint32_t { Solid = 0, RoundRect = 1, Glyph = 2 };

    struct UIVertex {
        glm::vec2 pos;     // px
        glm::vec2 uv;      // atlas coords
        glm::vec2 local;   // px from rect center
        glm::vec4 color;
        glm::vec4 shape;   // halfW, halfH, radius, kind
    };

}