#include "scribe/ui_manager.hpp"
#include <SDL3/SDL.h>
#include <functional>
#include <iostream>

namespace scribe {

    namespace {

        // overlays drawn last
        void collectOverlays(UIElement* e, std::vector<UIElement*>& out) {
            if (!e || !e->isVisible()) return;
            if (e->isOverlay()) { out.push_back(e); return; }
            for (const auto& c : e->getChildren()) collectOverlays(c.get(), out);
        }

        UIElement* hitNode(UIElement* e, glm::vec2 p, const Rect& clip, bool skipOverlays) {
            if (!e || !e->isVisible()) return nullptr;
            if (skipOverlays && e->isOverlay()) return nullptr;

            const Rect self{e->getAbsolutePosition(), e->getSize()};
            const Rect childClip = e->clipsChildren() ? intersect(clip, self) : clip;

            if (childClip.contains(p)) {
                const auto& kids = e->getChildren();
                for (auto it = kids.rbegin(); it != kids.rend(); ++it) {
                    if (UIElement* hit = hitNode(it->get(), p, childClip, skipOverlays)) return hit;
                }
            }

            if (e->isHitTestable() && clip.contains(p) && self.contains(p)) return e;
            return nullptr;
        }

    }

    UIManager::UIManager() {
        m_input.setFocus = [this](UIElement* e) { setFocus(e); };
    }

    void UIManager::setFocus(UIElement* e) {
        if (e == m_input.focused) return;

        UIElement* old = m_input.focused;
        m_input.focused = e;

        if (old) old->onFocusLost();
        if (e)   e->onFocusGained();
        markDirty();
    }

    void UIManager::init(float screenWidth, float screenHeight) {
        m_screenSize = glm::vec2(screenWidth, screenHeight);

        setRootElement(
            std::make_shared<UIElement>(
                "RootCanvas",
                glm::vec2(0.0f),
                m_screenSize
            )
        );
    }

    void UIManager::setScreenSize(float width, float height) {
        if (m_screenSize.x == width && m_screenSize.y == height) return;

        m_screenSize = glm::vec2(width, height);

        if (m_rootElement) {
            m_rootElement->setSize(m_screenSize);
        }

        markDirty();
    }

    void UIManager::update(float deltaTime) {
        if (m_rootElement) {
            m_rootElement->update(deltaTime);
        }
    }

    // input routing

    UIElement* UIManager::hitTest(glm::vec2 p) const {
        if (!m_rootElement) return nullptr;
        const Rect screen{glm::vec2(0.0f), m_screenSize};

        std::vector<UIElement*> overlays;
        collectOverlays(m_rootElement.get(), overlays);
        for (auto it = overlays.rbegin(); it != overlays.rend(); ++it) {
            if (UIElement* hit = hitNode(*it, p, screen, false)) return hit;
        }
        return hitNode(m_rootElement.get(), p, screen, true);
    }

    void UIManager::updateHover() {
        UIElement* h = hitTest(m_input.mouse);
        if (h != m_input.hovered) {
            m_input.hovered = h;
            markDirty();
        }
    }

    void UIManager::onEvent(const SDL_Event& event) {
        if (!m_rootElement) return;

        const bool leftUp = event.type == SDL_EVENT_MOUSE_BUTTON_UP && event.button.button == SDL_BUTTON_LEFT;

        switch (event.type) {
            case SDL_EVENT_MOUSE_MOTION:
                m_input.mouse = glm::vec2(event.motion.x, event.motion.y);
                updateHover();
                break;

            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                m_input.mouse = glm::vec2(event.button.x, event.button.y);
                updateHover();
                if (!m_input.window) m_input.window = SDL_GetWindowFromID(event.button.windowID);

                if (event.button.button == SDL_BUTTON_LEFT) {
                    // focus breaking
                    if (m_input.focused && m_input.hovered != m_input.focused) setFocus(nullptr);

                    if (m_input.hovered != m_input.captured) {
                        m_input.captured = m_input.hovered;
                        markDirty();
                    }
                }
                break;

            case SDL_EVENT_WINDOW_FOCUS_LOST:
                setFocus(nullptr);
                break;

            case SDL_EVENT_MOUSE_BUTTON_UP:
                m_input.mouse = glm::vec2(event.button.x, event.button.y);
                updateHover();
                break;

            case SDL_EVENT_WINDOW_MOUSE_LEAVE:
                m_input.mouse = glm::vec2(-1.0f);
                updateHover();
                break;

            default:
                break;
        }

        m_rootElement->onEvent(event);

        if (leftUp && m_input.captured) {
            m_input.captured = nullptr;
            markDirty();
        }
    }

    void UIManager::setRootElement(std::shared_ptr<UIElement> root) {
        m_rootElement = std::move(root);

        if (m_rootElement) {
            m_rootElement->setDirtyCallback([this]() {
                markDirty();
            });
            m_rootElement->setInputState(&m_input);
        }

        m_input.hovered = nullptr;
        m_input.captured = nullptr;
        m_input.focused = nullptr;
        markDirty();
    }

    void UIManager::rebuildGeometry() {
        if (!m_isDirty || !m_rootElement) return;

        m_drawList.clear(Rect{glm::vec2(0.0f), m_screenSize});

        // overlays are on topp
        std::vector<std::shared_ptr<UIElement>> overlays;

        std::function<void(const std::shared_ptr<UIElement>&)> draw =
            [&](const std::shared_ptr<UIElement>& e) {
                if (!e || !e->isVisible()) return;
                if (e->isOverlay()) { overlays.push_back(e); return; }

                e->draw(m_drawList);

                const bool clip = e->clipsChildren();
                if (clip) m_drawList.pushClip(Rect{e->getAbsolutePosition(), e->getSize()});
                for (const auto& c : e->getChildren()) draw(c);
                if (clip) m_drawList.popClip();
        };

        draw(m_rootElement);
        for (size_t i = 0; i < overlays.size(); ++i) {
            overlays[i]->draw(m_drawList);
            for (const auto& c : overlays[i]->getChildren()) draw(c);
        }

        m_drawList.finish();
        m_isDirty = false;
    }

}