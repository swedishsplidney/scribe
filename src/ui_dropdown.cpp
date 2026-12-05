#include "scribe/ui_dropdown.hpp"
#include <iostream>

#include "scribe/ui_draw.hpp"
#include "scribe/ui_theme.hpp"

namespace scribe {

    UIDropdown::UIDropdown(const std::string& name, glm::vec2 position, glm::vec2 size, const std::string& title, bool defualtExpanded)
        : UIElement(name, position, size), m_title(title), m_isExpanded(defualtExpanded) {
        setDrawsBackground(false);

        m_headerHeight = 28.0f;

        m_contentContainer = std::make_shared<UIElement>(name + "_Content", glm::vec2(0.0f, m_headerHeight), glm::vec2(size.x, size.y - m_headerHeight));
        m_contentContainer->setDrawsBackground(false);
        m_contentContainer->setVisible(m_isExpanded);
    }

    void UIDropdown::setExpanded(bool expanded) {
        if (m_isExpanded != expanded) {
            m_isExpanded = expanded;
            if (m_contentContainer) {
                m_contentContainer->setVisible(m_isExpanded);
            }
            if (m_onToggleCallback) {
                m_onToggleCallback(m_isExpanded);
            }

            // redraw
            SDL_Event refreshEvent;
            SDL_zero(refreshEvent);
            refreshEvent.type = SDL_EVENT_USER;
            markDirty();
        }
    }

    void UIDropdown::update(float deltaTime) {
        UIElement::update(deltaTime);
        if (m_contentContainer) {
            if (m_isExpanded) {
                m_contentContainer->update(deltaTime);
            }
        }
    }

    void UIDropdown::onEvent(const SDL_Event& event) {
        UIElement::onEvent(event);
        if (m_contentContainer) {
        }

        // click detection
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            if (event.button.button == SDL_BUTTON_LEFT) {
                if (event.button.timestamp == m_lastClickTimestamp) {
                    return;
                }

                glm::vec2 absPos = getAbsolutePosition();
                float mouseX = event.button.x;
                float mouseY = event.button.y;

                float hitBoxOffsetX = 0.0f;
                float hitBoxOffsetY = 0.0f;

                float minX = absPos.x + hitBoxOffsetX;
                float maxX = absPos.x + m_size.x + hitBoxOffsetX;
                float minY = absPos.y + hitBoxOffsetY;
                float maxY = absPos.y + m_headerHeight + hitBoxOffsetY;

                if (mouseX >= minX && mouseX <= maxX && mouseY >= minY && mouseY <= maxY) {
                    m_lastClickTimestamp = event.button.timestamp;

                    setExpanded(!m_isExpanded);
                }
            }
        }
    }

    void UIDropdown::generateGeometry(std::vector<UIVertex>& vertices, std::vector<UIIndex>& indices) {
        if (!m_visible) return;

        glm::vec2 absPos = getAbsolutePosition();
        glm::vec4 headerColor(0.016f, 0.018f, 0.023f, 1.0f);

        pushQuad(vertices, indices, absPos, glm::vec2(m_size.x, m_headerHeight), theme::header);

        if (m_fontLoader) {
            std::string indicator = m_isExpanded ? "v  " : ">  ";
            glm::vec4 textColor(0.85f, 0.85f, 0.90f, 1.0f);
            m_fontLoader->generateTextGeometry(indicator + m_title, glm::vec2(absPos.x + 10.0f, absPos.y + 19.0f), textColor, vertices, indices);
        }

        if (m_isExpanded && m_contentContainer) {
            m_contentContainer->generateGeometry(vertices, indices);
        }
    }

    void UIDropdown::addContentElement(const std::shared_ptr<UIElement>& element) {
        if (m_contentContainer) {
            if (m_children.empty()) addChild(m_contentContainer);
            m_contentContainer->addChild(element);
        }
    }

}
