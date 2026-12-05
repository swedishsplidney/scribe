#pragma once

#include <glm/vec2.hpp>

namespace scribe {

    class UIElement;

    struct UIInputState {
        glm::vec2  mouse{-1.0f, -1.0f};
        UIElement* hovered{nullptr};
        UIElement* captured{nullptr};
    };

}