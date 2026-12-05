#include "scribe/draw_list.hpp"
#include "scribe/font_loader.hpp"
#include "scribe/ui_draw.hpp"

namespace scribe {

    void DrawList::clear(Rect root) {
        m_vertices.clear();
        m_indices.clear();
        m_cmds.clear();
        m_clipStack.clear();
        m_clipStack.push_back(root);
        m_cmdStart = 0;
    }
    
    void DrawList::closeCmd() {
        const uint32_t end = static_cast<uint32_t>(m_indices.size());
        if (end > m_cmdStart) {
            m_cmds.push_back(DrawCmd{m_clipStack.back(), m_cmdStart, end - m_cmdStart});
        }
        m_cmdStart = end;
    }

    void DrawList::pushClip(Rect r) {
        closeCmd();
        m_clipStack.push_back(intersect(m_clipStack.back(), r));
    }

    void DrawList::popClip() {
        if (m_clipStack.size() <= 1) return;
        closeCmd();
        m_clipStack.pop_back();
    }

    void DrawList::finish() {
        closeCmd();
    }

    void DrawList::rect(glm::vec2 pos, glm::vec2 size, const glm::vec4& color, float radius) {
        pushQuad(m_vertices, m_indices, pos, size, color, radius);
    }

    void DrawList::rectGradient(glm::vec2 pos, glm::vec2 size,
                                const glm::vec4& tl, const glm::vec4& tr,
                                const glm::vec4& br, const glm::vec4& bl) {
        pushQuadColors(m_vertices, m_indices, pos, size, tl, tr, br, bl);
    }

    void DrawList::text(FontLoader& font, const std::string& str, glm::vec2 pos, const glm::vec4& color) {
        font.generateTextGeometry(str, pos, color, m_vertices, m_indices);
    }

}