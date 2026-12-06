#include "scribe/ui_input_box.hpp"
#include "scribe/draw_list.hpp"
#include "scribe/ui_theme.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace scribe {

    namespace {
        constexpr float kPadX = 6.0f;
        constexpr float kDragThreshold = 3.0f;
        constexpr float kBlinkPeriod = 1.0f;

        bool parseFloat(const std::string& s, float& out) {
            if (s.empty()) return false;
            char* end = nullptr;
            const float v = std::strtof(s.c_str(), &end);
            if (end == s.c_str() || *end != '\0' || !std::isfinite(v)) return false;
            out = v;
            return true;
        }
    }

    // construction

    UIInputBox::UIInputBox(const std::string& name, glm::vec2 position, glm::vec2 size, float initialValue)
        : UIElement(name, position, size), m_isNumberMode(true), m_value(initialValue) {
        setHitTestable(true);
        updateTextFromValue();
    }

    UIInputBox::UIInputBox(const std::string& name, glm::vec2 position, glm::vec2 size, const std::string& initialText)
        : UIElement(name, position, size), m_isNumberMode(false), m_text(initialText) {
        setHitTestable(true);
    }

    void UIInputBox::setNumberMode(bool enabled, float minVal, float maxVal, float dragSpeed) {
        m_isNumberMode = enabled;
        m_minValue = minVal;
        m_maxValue = maxVal;
        m_dragSpeed = dragSpeed;
        if (enabled) {
            float parsed;
            if (parseFloat(m_text, parsed)) m_value = parsed;
            m_value = std::clamp(m_value, m_minValue, m_maxValue);
            updateTextFromValue();
        }
        markDirty();
    }

    void UIInputBox::setDecimals(int decimals) {
        m_decimals = std::clamp(decimals, 0, 6);
        if (m_isNumberMode && !m_isEditing) updateTextFromValue();
        markDirty();
    }

    // value / text

    void UIInputBox::setValue(float value) {
        value = std::clamp(value, m_minValue, m_maxValue);
        if (value == m_value) return;
        m_value = value;
        if (!m_isEditing) updateTextFromValue();
        markDirty();
        if (m_onValueChanged) m_onValueChanged(m_value);
    }

    void UIInputBox::setValueWithoutCallback(float value) {
        m_value = std::clamp(value, m_minValue, m_maxValue);
        if (m_isEditing) return;
        updateTextFromValue();
        markDirty();
    }

    void UIInputBox::setText(const std::string& text) {
        m_text = text;
        m_caret = std::min(m_caret, m_text.size());
        if (m_isNumberMode) {
            float parsed;
            if (parseFloat(m_text, parsed)) m_value = std::clamp(parsed, m_minValue, m_maxValue);
        }
        markDirty();
        if (m_onTextChanged) m_onTextChanged(m_text);
    }

    void UIInputBox::setTextWithoutCallback(const std::string& text) {
        if (m_isEditing) return;
        m_text = text;
        markDirty();
    }

    void UIInputBox::updateTextFromValue() {
        char buf[48];

        float displayValue = m_value;
        const float precision = std::pow(10.0f, m_decimals);

        // dont display a negative zero
        if (std::abs(displayValue) < 0.5f / precision) displayValue = 0.0f;

        std::snprintf(buf, sizeof(buf), "%.*f", m_decimals, static_cast<double>(displayValue));
        m_text = buf;
    }

    // focus

    void UIInputBox::onFocusGained() {
        if (m_isEditing) return;
        m_isEditing = true;
        m_commitOnBlur = true;
        m_selectAll = true;
        m_valueBeforeEdit = m_value;
        m_textBeforeEdit = m_text;
        m_caret = m_text.size();
        m_scrollX = 0.0f;

        if (auto* s = inputState()) m_window = s->window;
        if (m_window) SDL_StartTextInput(m_window);
        resetCaretBlink();
    }

    void UIInputBox::onFocusLost() {
        if (!m_isEditing) return;

        const bool commit = m_commitOnBlur;
        m_commitOnBlur = true;
        m_isEditing = false;
        m_selectAll = false;
        if (m_window) SDL_StopTextInput(m_window);

        if (m_isNumberMode) {
            float parsed = m_valueBeforeEdit;
            if (!commit || !parseFloat(m_text, parsed)) parsed = m_valueBeforeEdit;
            m_value = std::clamp(parsed, m_minValue, m_maxValue);
            updateTextFromValue();
            if (m_value != m_valueBeforeEdit && m_onValueChanged) m_onValueChanged(m_value);
        } else {
            if (!commit) m_text = m_textBeforeEdit;
            if (m_text != m_textBeforeEdit && m_onTextChanged) m_onTextChanged(m_text);
        }
        markDirty();
    }

    void UIInputBox::finishEdit(bool commit) {
        m_commitOnBlur = commit;
        releaseFocus();
    }

    // events

    void UIInputBox::onEvent(const SDL_Event& event) {
        UIElement::onEvent(event);

        switch (event.type) {
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                if (event.button.button != SDL_BUTTON_LEFT || !isCaptured()) break;
                if (m_isEditing) {
                    placeCaret(event.button.x);
                } else {
                    m_isScrubbing = false;
                    m_dragTravel = 0.0f;
                }
                break;

            case SDL_EVENT_MOUSE_MOTION:
                if (isCaptured() && m_isNumberMode && !m_isEditing) {
                    m_dragTravel += std::abs(event.motion.xrel);
                    if (!m_isScrubbing && m_dragTravel > kDragThreshold) m_isScrubbing = true;

                    if (m_isScrubbing) {
                        const SDL_Keymod mod = SDL_GetModState();
                        float speed = m_dragSpeed;
                        if (mod & SDL_KMOD_SHIFT)     speed *= 0.1f;
                        else if (mod & SDL_KMOD_CTRL) speed *= 10.0f;
                        setValue(m_value + event.motion.xrel * speed);
                    }
                }
                break;

            case SDL_EVENT_MOUSE_BUTTON_UP:
                if (event.button.button != SDL_BUTTON_LEFT) break;
                if (isCaptured() && isHovered() && !m_isScrubbing && !m_isEditing) requestFocus();
                m_isScrubbing = false;
                break;

            case SDL_EVENT_TEXT_INPUT:
                if (m_isEditing && event.text.text) typeText(event.text.text);
                break;

            case SDL_EVENT_KEY_DOWN:
                if (m_isEditing) handleKey(event.key);
                break;

            default:
                break;
        }
    }

    void UIInputBox::typeText(const char* utf8) {
        std::string next = m_selectAll ? std::string() : m_text;
        size_t caret = m_selectAll ? 0 : std::min(m_caret, m_text.size());
        bool inserted = false;

        for (const char* p = utf8; *p; ++p) {
            const unsigned char u = static_cast<unsigned char>(*p);
            if (u < 32 || u >= 127) continue;
            if (m_maxLength && next.size() >= m_maxLength) break;

            bool ok = true;
            if (m_charFilter) {
                ok = m_charFilter(*p);
            } else if (m_isNumberMode) {
                if (*p >= '0' && *p <= '9') ok = true;
                else if (*p == '.')         ok = next.find('.') == std::string::npos;
                else if (*p == '-')         ok = caret == 0 && (next.empty() || next[0] != '-');
                else                        ok = false;
            }
            if (ok) {
                next.insert(caret, 1, *p);
                ++caret;
                inserted = true;
            }
        }

        if (!inserted) return;
        m_text = next;
        m_caret = caret;
        m_selectAll = false;
        resetCaretBlink();
    }

    void UIInputBox::handleKey(const SDL_KeyboardEvent& key) {
        const bool ctrl = (key.mod & SDL_KMOD_CTRL) != 0;

        switch (key.key) {
            case SDLK_RETURN:
            case SDLK_KP_ENTER:
                finishEdit(true);
                return;
            case SDLK_ESCAPE:
                finishEdit(false);
                return;

            case SDLK_BACKSPACE:
                if (m_selectAll)        { m_text.clear(); m_caret = 0; m_selectAll = false; }
                else if (m_caret > 0)   { m_text.erase(--m_caret, 1); }
                break;
            case SDLK_DELETE:
                if (m_selectAll)                  { m_text.clear(); m_caret = 0; m_selectAll = false; }
                else if (m_caret < m_text.size()) { m_text.erase(m_caret, 1); }
                break;

            case SDLK_LEFT:
                if (m_selectAll)      { m_caret = 0; m_selectAll = false; }
                else if (m_caret > 0) { --m_caret; }
                break;
            case SDLK_RIGHT:
                if (m_selectAll)                  { m_caret = m_text.size(); m_selectAll = false; }
                else if (m_caret < m_text.size()) { ++m_caret; }
                break;
            case SDLK_HOME:
                m_caret = 0;
                m_selectAll = false;
                break;
            case SDLK_END:
                m_caret = m_text.size();
                m_selectAll = false;
                break;

            case SDLK_A:
                if (!ctrl) return;
                m_selectAll = true;
                break;
            case SDLK_C:
                if (ctrl) SDL_SetClipboardText(m_text.c_str());
                return;
            case SDLK_X:
                if (ctrl && m_selectAll) {
                    SDL_SetClipboardText(m_text.c_str());
                    m_text.clear();
                    m_caret = 0;
                    m_selectAll = false;
                    break;
                }
                return;
            case SDLK_V:
                if (ctrl) {
                    if (char* clip = SDL_GetClipboardText()) { typeText(clip); SDL_free(clip); }
                }
                return;

            default:
                return;
        }
        resetCaretBlink();
    }

    // caret placed to click location
    void UIInputBox::placeCaret(float mouseX) {
        if (!m_fontLoader) return;

        const float relX = mouseX - (getAbsolutePosition().x + kPadX) + m_scrollX;
        size_t best = 0;
        float bestDist = std::abs(relX);
        for (size_t i = 1; i <= m_text.size(); ++i) {
            const float d = std::abs(m_fontLoader->measureText(m_text.substr(0, i)) - relX);
            if (d < bestDist) { bestDist = d; best = i; }
        }
        m_caret = best;
        m_selectAll = false;
        resetCaretBlink();
    }

    // caret

    void UIInputBox::resetCaretBlink() {
        m_caretTimer = 0.0f;
        m_caretVisible = true;
        markDirty();
    }

    void UIInputBox::update(float deltaTime) {
        UIElement::update(deltaTime);
        if (!m_isEditing) return;

        m_caretTimer += deltaTime;
        const bool visible = std::fmod(m_caretTimer, kBlinkPeriod) < kBlinkPeriod * 0.5f;
        if (visible != m_caretVisible) {
            m_caretVisible = visible;
            markDirty();
        }
    }

    // drawing

    void UIInputBox::draw(DrawList& dl) {
        if (!m_visible) return;

        const glm::vec2 p = getAbsolutePosition();

        glm::vec4 bg = m_bgColor;
        if (m_isEditing)       bg = m_focusedBgColor;
        else if (isHovered())  bg = m_bgColor + glm::vec4(0.014f, 0.015f, 0.019f, 0.0f);

        dl.rect(p, m_size, bg, m_cornerRadius);

        if (!m_fontLoader) return;

        const float innerX = p.x + kPadX;
        const float innerW = std::max(0.0f, m_size.x - 2.0f * kPadX);
        const float baseline = p.y + m_size.y * 0.5f + 5.0f;
        const float textW = m_fontLoader->measureText(m_text);

        // scroll
        if (m_isEditing) {
            const float caretPx = m_fontLoader->measureText(m_text.substr(0, std::min(m_caret, m_text.size())));
            if (caretPx - m_scrollX > innerW) m_scrollX = caretPx - innerW;
            if (caretPx - m_scrollX < 0.0f)   m_scrollX = caretPx;
            m_scrollX = std::clamp(m_scrollX, 0.0f, std::max(0.0f, textW - innerW + 2.0f));
        } else {
            m_scrollX = 0.0f;
        }

        const float textX = innerX - m_scrollX;

        // clip
        dl.pushClip(Rect{glm::vec2(p.x + 2.0f, p.y), glm::vec2(std::max(0.0f, m_size.x - 4.0f), m_size.y)});

        if (m_isEditing && m_selectAll && !m_text.empty()) {
            dl.rect(glm::vec2(textX - 2.0f, p.y + 3.0f), glm::vec2(textW + 4.0f, m_size.y - 6.0f),
                    theme::selection, 2.0f);
        }

        dl.text(*m_fontLoader, m_text, glm::vec2(textX, baseline), m_textColor);

        if (m_isEditing && !m_selectAll && m_caretVisible) {
            const float caretX = textX + m_fontLoader->measureText(m_text.substr(0, std::min(m_caret, m_text.size())));
            dl.rect(glm::vec2(caretX, p.y + 4.0f), glm::vec2(1.0f, m_size.y - 8.0f), m_textColor);
        }

        dl.popClip();
    }

}