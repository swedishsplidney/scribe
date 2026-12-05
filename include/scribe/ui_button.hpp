#pragma once

#include "scribe/ui_element.hpp"
#include "scribe/ui_draw.hpp"
#include "scribe/font_loader.hpp"
#include <glm/common.hpp>
#include <glm/vec3.hpp>
#include <functional>
#include <string>

namespace scribe {

    class UIButton : public UIElement {
    public:
        UIButton(const std::string& name, glm::vec2 position, glm::vec2 size,
                 const std::string& text, std::function<void()> onClick)
            : UIElement(name, position, size), m_text(text), m_onClickCallback(std::move(onClick)) {
            setHitTestable(true);
        }

        void setFontLoader(std::shared_ptr<FontLoader> fontLoader) { m_fontLoader = std::move(fontLoader); markDirty(); }
        void setText(const std::string& text) { if (m_text == text) return; m_text = text; markDirty(); }

        void generateGeometry(std::vector<UIVertex>& vertices, std::vector<UIIndex>& indices) override {
            if (!m_visible) return;
            const glm::vec2 absPos = getAbsolutePosition();

            if (m_drawsBackground) {
                const bool over = isHovered();
                const bool down = isCaptured() && over;

                glm::vec4 bg = m_color;
                if (down) {
                    bg = glm::vec4(glm::vec3(bg) * 0.80f, bg.a);
                } else if (over) {
                    bg = glm::vec4(glm::min(glm::vec3(bg) + 0.06f, glm::vec3(1.0f)), bg.a);
                }
                pushQuad(vertices, indices, absPos, m_size, bg, m_cornerRadius);
            }

            if (!m_text.empty() && m_fontLoader) {
                const float textWidth = m_fontLoader->measureText(m_text);
                const glm::vec2 textPos(absPos.x + (m_size.x - textWidth) * 0.5f,
                                        absPos.y + m_size.y * 0.5f + 4.0f);
                m_fontLoader->generateTextGeometry(m_text, textPos, glm::vec4(0.9f, 0.9f, 0.95f, 1.0f),
                                                   vertices, indices);
            }
        }

        void onEvent(const SDL_Event& event) override {
            UIElement::onEvent(event);

            // click (w/ release)
            if (event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT) {
                if (isCaptured() && isHovered() && m_onClickCallback) m_onClickCallback();
            }
        }

    private:
        std::string m_text;
        std::shared_ptr<FontLoader> m_fontLoader;
        std::function<void()> m_onClickCallback;
    };

}