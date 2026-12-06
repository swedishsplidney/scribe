#pragma once

#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <vector>
#include <string>
#include <memory>
#include <cstdint>
#include <functional>
#include <SDL3/SDL_events.h>
#include "scribe/ui_vertex.hpp"
#include "scribe/ui_input.hpp"

namespace scribe {
    class DrawList;

    class UIElement : public std::enable_shared_from_this<UIElement> {
    public:
        UIElement(const std::string& name, glm::vec2 position, glm::vec2 size);
        virtual ~UIElement() = default;

        // hierarchy management
        void addChild(std::shared_ptr<UIElement> child);
        void setParent(std::shared_ptr<UIElement> parent) { m_parent = parent; }
        bool isParentExpired() const { return m_parent.expired(); }

        // lifecycle methods
        virtual void update(float deltaTime);
        virtual void onEvent(const SDL_Event& event);

        virtual void generateGeometry(std::vector<UIVertex>& vertices, std::vector<UIIndex>& indices);

        // getters & setters
        const std::string& getName() const { return m_name; }
        glm::vec2 getAbsolutePosition() const;
        glm::vec2 getSize() const { return m_size; }

        void setPosition(glm::vec2 p) { if (m_position == p) return; m_position = p; markDirty(); }
        virtual void setSize(glm::vec2 s) { if (m_size == s) return; m_size = s; markDirty(); }

        glm::vec2 getPosition() const { return m_position; }

        glm::vec4 getColor() const { return m_color; }
        void setColor(glm::vec4 c) { if (m_color == c) return; m_color = c; markDirty(); }

        bool isVisible() const { return m_visible; }
        void setVisible(bool v) { if (m_visible == v) return; m_visible = v; markDirty(); }

        bool drawsBackground() const { return m_drawsBackground; }
        void setDrawsBackground(bool d) { if (m_drawsBackground == d) return; m_drawsBackground = d; markDirty(); }

        const std::vector<std::shared_ptr<UIElement>>& getChildren() const { return m_children; }

        void markDirty();
        void setDirtyCallback(std::function<void()> cb) { m_onDirty = std::move(cb); }
        bool isOverlay() const { return m_overlay; }
        void setOverlay(bool o) { m_overlay = o; }
        float getCornerRadius() const { return m_cornerRadius; }
        void setCornerRadius(float r) { if (m_cornerRadius == r) return; m_cornerRadius = r; markDirty(); }

        virtual void draw(DrawList& dl);

        bool clipsChildren() const { return m_clipChildren; }
        void setClipChildren(bool c) { if (m_clipChildren == c) return; m_clipChildren = c; markDirty(); }

        // input routing
        bool isHitTestable() const { return m_hitTestable || m_drawsBackground; }
        void setHitTestable(bool h) { m_hitTestable = h; }
        bool isHovered() const;
        bool isCaptured() const;
        void setInputState(UIInputState* s) { m_inputState = s; }
        UIInputState* inputState() const;

        // focus
        bool hasFocus() const;
        void requestFocus();
        void releaseFocus();
        virtual void onFocusGained() {}
        virtual void onFocusLost() {}

    protected:
        std::string m_name;
        glm::vec2 m_position;
        glm::vec2 m_size;

        glm::vec4 m_color{0.15f, 0.16f, 0.20f, 0.95f};
        bool m_visible{true};
        bool m_drawsBackground{false};

        std::weak_ptr<UIElement> m_parent;
        std::vector<std::shared_ptr<UIElement>> m_children;
        float m_cornerRadius{0.0f}; bool m_overlay{false}; std::function<void()> m_onDirty;

        bool m_clipChildren{false};

        bool m_hitTestable{false};
        UIInputState* m_inputState{nullptr};
    };

}