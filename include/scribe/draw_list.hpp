#pragma once

#include "scribe/ui_vertex.hpp"
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <glm/common.hpp>
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace scribe {

    class FontLoader;

    struct Rect {
        glm::vec2 pos{0.0f};
        glm::vec2 size{0.0f};

        glm::vec2 max() const { return pos + size; }
        bool contains(glm::vec2 p) const {
            return p.x >= pos.x && p.y >= pos.y && p.x <= pos.x + size.x && p.y <= pos.y + size.y;
        }
    };

    inline Rect intersect(const Rect& a, const Rect& b) {
        const glm::vec2 lo = glm::max(a.pos, b.pos);
        const glm::vec2 hi = glm::min(a.max(), b.max());
        return Rect{lo, glm::max(hi - lo, glm::vec2(0.0f))};
    }

    struct DrawCmd {
        Rect     clip;
        uint32_t indexOffset{0};
        uint32_t indexCount{0};
    };

    class DrawList {
    public:
        // start a new frame
        void clear(Rect root);

        // clipping
        void pushClip(Rect r);
        void popClip();
        Rect currentClip() const { return m_clipStack.back(); }

        void finish();

        // drawing helpers
        void rect(glm::vec2 pos, glm::vec2 size, const glm::vec4& color, float radius = 0.0f);
        void rectGradient(glm::vec2 pos, glm::vec2 size,
                          const glm::vec4& tl, const glm::vec4& tr,
                          const glm::vec4& br, const glm::vec4& bl);
        void text(FontLoader& font, const std::string& str, glm::vec2 pos, const glm::vec4& color);

        std::vector<UIVertex>& vertices() { return m_vertices; }
        std::vector<UIIndex>&  indices()  { return m_indices; }
        const std::vector<UIVertex>& vertices() const { return m_vertices; }
        const std::vector<UIIndex>&  indices()  const { return m_indices; }

        const std::vector<DrawCmd>& commands() const { return m_cmds; }

    private:
        void closeCmd();

        std::vector<UIVertex> m_vertices;
        std::vector<UIIndex>  m_indices;
        std::vector<DrawCmd>  m_cmds;
        std::vector<Rect>     m_clipStack;
        uint32_t              m_cmdStart{0};
    };

}