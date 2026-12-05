#pragma once

#include <vulkan/vulkan.h>
#include <glm/vec2.hpp>
#include <cstdint>
#include <string>
#include <vector>

#include "scribe/font_loader.hpp"
#include "scribe/ui_vertex.hpp"

namespace scribe::vk {

    struct UIRendererCreateInfo {
        VkPhysicalDevice physicalDevice{VK_NULL_HANDLE};
        VkDevice         device{VK_NULL_HANDLE};
        VkQueue          queue{VK_NULL_HANDLE};
        uint32_t         queueFamily{0};
        VkFormat         colorFormat{VK_FORMAT_UNDEFINED};
        uint32_t         framesInFlight{2};

        // hard caps per frame
        uint32_t maxVertices{1u << 17};
        uint32_t maxIndices{1u << 18};

        std::string shaderDir{SCRIBE_SHADER_DIR};
    };

    class UIRenderer {
    public:
        UIRenderer() = default;
        ~UIRenderer() { shutdown(); }

        UIRenderer(const UIRenderer&) = delete;
        UIRenderer& operator=(const UIRenderer&) = delete;

        bool init(const UIRendererCreateInfo& info);
        void shutdown();

        bool uploadFontAtlas(const FontLoader& font);

        void record(VkCommandBuffer cmd, uint32_t frameIndex,
                    const std::vector<UIVertex>& vertices,
                    const std::vector<UIIndex>& indices,
                    VkExtent2D extent);

    private:
        struct Buffer {
            VkBuffer       buffer{VK_NULL_HANDLE};
            VkDeviceMemory memory{VK_NULL_HANDLE};
            VkDeviceSize   size{0};
            void*          mapped{nullptr};
        };

        struct FrameBuffers {
            Buffer vertex;
            Buffer index;
        };

        uint32_t findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) const;
        bool createBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                          VkMemoryPropertyFlags props, Buffer& out, bool map);
        void destroyBuffer(Buffer& b);
        void destroyAtlas();
        bool createPipeline(VkFormat colorFormat, const std::string& shaderDir);

        VkPhysicalDevice m_phys{VK_NULL_HANDLE};
        VkDevice         m_dev{VK_NULL_HANDLE};
        VkQueue          m_queue{VK_NULL_HANDLE};
        uint32_t         m_queueFamily{0};

        uint32_t m_maxVertices{0};
        uint32_t m_maxIndices{0};
        bool     m_warnedOverflow{false};

        VkCommandPool m_uploadPool{VK_NULL_HANDLE};
        std::vector<FrameBuffers> m_frames;

        VkDescriptorSetLayout m_setLayout{VK_NULL_HANDLE};
        VkDescriptorPool      m_descPool{VK_NULL_HANDLE};
        VkDescriptorSet       m_descSet{VK_NULL_HANDLE};
        VkPipelineLayout      m_pipelineLayout{VK_NULL_HANDLE};
        VkPipeline            m_pipeline{VK_NULL_HANDLE};
        VkSampler             m_sampler{VK_NULL_HANDLE};

        VkImage        m_atlasImage{VK_NULL_HANDLE};
        VkDeviceMemory m_atlasMemory{VK_NULL_HANDLE};
        VkImageView    m_atlasView{VK_NULL_HANDLE};
    };

}