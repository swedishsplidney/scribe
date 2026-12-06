#pragma once

#include <glm/vec2.hpp>
#include <functional>

struct SDL_Window;

namespace scribe {

    class UIElement;

    struct UIInputState {
        glm::vec2  mouse{-1.0f, -1.0f};
        UIElement* hovered{nullptr};
        UIElement* captured{nullptr};
        UIElement* focused{nullptr};

        SDL_Window* window{nullptr};

        std::function<void(UIElement*)> setFocus;
    };

}