#include "scribe_vulkan.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <iostream>

#define VK_TRY(expr)                                                              \
    do {                                                                          \
        VkResult r_ = (expr);                                                     \
        if (r_ != VK_SUCCESS) {                                                   \
            std::cerr << "[scribe-vk] " #expr " failed (" << r_ << ") at "        \
                      << __FILE__ << ":" << __LINE__ << std::endl;                \
            return false;                                                         \
        }                                                                         \
    } while (0)

namespace scribe::vk {

    namespace {

        bool readFile(const std::string& path, std::vector<char>& out) {
            std::ifstream f(path, std::ios::binary | std::ios::ate);
            if (!f.is_open()) {
                std::cerr << "[scribe-vk] could not open " << path << std::endl;
                return false;
            }
            out.resize(static_cast<size_t>(f.tellg()));
            f.seekg(0);
            f.read(out.data(), static_cast<std::streamsize>(out.size()));
            return true;
        }

        VkShaderModule makeModule(VkDevice dev, const std::vector<char>& code) {
            VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            ci.codeSize = code.size();
            ci.pCode = reinterpret_cast<const uint32_t*>(code.data());
            VkShaderModule m = VK_NULL_HANDLE;
            if (vkCreateShaderModule(dev, &ci, nullptr, &m) != VK_SUCCESS) return VK_NULL_HANDLE;
            return m;
        }

        void imageBarrier(VkCommandBuffer cmd, VkImage image,
                          VkImageLayout oldLayout, VkImageLayout newLayout,
                          VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
                          VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess) {
            VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            b.srcStageMask = srcStage;
            b.srcAccessMask = srcAccess;
            b.dstStageMask = dstStage;
            b.dstAccessMask = dstAccess;
            b.oldLayout = oldLayout;
            b.newLayout = newLayout;
            b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = image;
            b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

            VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dep.imageMemoryBarrierCount = 1;
            dep.pImageMemoryBarriers = &b;
            vkCmdPipelineBarrier2(cmd, &dep);
        }

    }

    // memory helpers

    uint32_t UIRenderer::findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags props) const {
        VkPhysicalDeviceMemoryProperties mp;
        vkGetPhysicalDeviceMemoryProperties(m_phys, &mp);
        for (uint32_t i = 0; i < mp.memoryTypeCount; ++i) {
            if ((typeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & props) == props) return i;
        }
        return UINT32_MAX;
    }

    bool UIRenderer::createBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                                  VkMemoryPropertyFlags props, Buffer& out, bool map) {
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = size;
        bi.usage = usage;
        bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        VK_TRY(vkCreateBuffer(m_dev, &bi, nullptr, &out.buffer));

        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(m_dev, out.buffer, &req);

        const uint32_t type = findMemoryType(req.memoryTypeBits, props);
        if (type == UINT32_MAX) {
            std::cerr << "[scribe-vk] no suitable memory type" << std::endl;
            return false;
        }

        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = type;
        VK_TRY(vkAllocateMemory(m_dev, &ai, nullptr, &out.memory));
        VK_TRY(vkBindBufferMemory(m_dev, out.buffer, out.memory, 0));

        out.size = size;
        if (map) VK_TRY(vkMapMemory(m_dev, out.memory, 0, VK_WHOLE_SIZE, 0, &out.mapped));
        return true;
    }

    void UIRenderer::destroyBuffer(Buffer& b) {
        if (b.mapped) vkUnmapMemory(m_dev, b.memory);
        if (b.buffer) vkDestroyBuffer(m_dev, b.buffer, nullptr);
        if (b.memory) vkFreeMemory(m_dev, b.memory, nullptr);
        b = {};
    }

    void UIRenderer::destroyAtlas() {
        if (m_atlasView)   vkDestroyImageView(m_dev, m_atlasView, nullptr);
        if (m_atlasImage)  vkDestroyImage(m_dev, m_atlasImage, nullptr);
        if (m_atlasMemory) vkFreeMemory(m_dev, m_atlasMemory, nullptr);
        m_atlasView = VK_NULL_HANDLE;
        m_atlasImage = VK_NULL_HANDLE;
        m_atlasMemory = VK_NULL_HANDLE;
    }

    // init

    bool UIRenderer::init(const UIRendererCreateInfo& ci) {
        m_phys = ci.physicalDevice;
        m_dev = ci.device;
        m_queue = ci.queue;
        m_queueFamily = ci.queueFamily;
        m_maxVertices = ci.maxVertices;
        m_maxIndices = ci.maxIndices;

        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pi.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pi.queueFamilyIndex = m_queueFamily;
        VK_TRY(vkCreateCommandPool(m_dev, &pi, nullptr, &m_uploadPool));

        // one vertex & index buffer per frame in flight
        m_frames.resize(ci.framesInFlight);
        for (auto& f : m_frames) {
            const VkMemoryPropertyFlags hostProps =
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            if (!createBuffer(sizeof(UIVertex) * m_maxVertices, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                              hostProps, f.vertex, true)) return false;
            if (!createBuffer(sizeof(UIIndex) * m_maxIndices, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                              hostProps, f.index, true)) return false;
        }

        // sampler
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.magFilter = VK_FILTER_LINEAR;
        si.minFilter = VK_FILTER_LINEAR;
        si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        si.maxLod = 0.0f;
        VK_TRY(vkCreateSampler(m_dev, &si, nullptr, &m_sampler));

        // descriptors
        VkDescriptorSetLayoutBinding binding{};
        binding.binding = 0;
        binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        binding.descriptorCount = 1;
        binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

        VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        li.bindingCount = 1;
        li.pBindings = &binding;
        VK_TRY(vkCreateDescriptorSetLayout(m_dev, &li, nullptr, &m_setLayout));

        VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1};
        VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpi.maxSets = 1;
        dpi.poolSizeCount = 1;
        dpi.pPoolSizes = &poolSize;
        VK_TRY(vkCreateDescriptorPool(m_dev, &dpi, nullptr, &m_descPool));

        VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        dai.descriptorPool = m_descPool;
        dai.descriptorSetCount = 1;
        dai.pSetLayouts = &m_setLayout;
        VK_TRY(vkAllocateDescriptorSets(m_dev, &dai, &m_descSet));

        return createPipeline(ci.colorFormat, ci.shaderDir);
    }

    bool UIRenderer::createPipeline(VkFormat colorFormat, const std::string& shaderDir) {
        std::vector<char> vertCode, fragCode;
        if (!readFile(shaderDir + "/ui.vert.spv", vertCode)) return false;
        if (!readFile(shaderDir + "/ui.frag.spv", fragCode)) return false;

        VkShaderModule vert = makeModule(m_dev, vertCode);
        VkShaderModule frag = makeModule(m_dev, fragCode);
        if (!vert || !frag) {
            std::cerr << "[scribe-vk] shader module creation failed" << std::endl;
            return false;
        }

        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vert;
        stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = frag;
        stages[1].pName = "main";

        // vertex layout
        VkVertexInputBindingDescription bindingDesc{0, sizeof(UIVertex), VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription attrs[5] = {
            {0, 0, VK_FORMAT_R32G32_SFLOAT,       static_cast<uint32_t>(offsetof(UIVertex, pos))},
            {1, 0, VK_FORMAT_R32G32_SFLOAT,       static_cast<uint32_t>(offsetof(UIVertex, uv))},
            {2, 0, VK_FORMAT_R32G32_SFLOAT,       static_cast<uint32_t>(offsetof(UIVertex, local))},
            {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, static_cast<uint32_t>(offsetof(UIVertex, color))},
            {4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, static_cast<uint32_t>(offsetof(UIVertex, shape))},
        };

        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 1;
        vi.pVertexBindingDescriptions = &bindingDesc;
        vi.vertexAttributeDescriptionCount = 5;
        vi.pVertexAttributeDescriptions = attrs;

        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = 1;
        vp.scissorCount = 1;

        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
        rs.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineColorBlendAttachmentState blend{};
        blend.blendEnable = VK_TRUE;
        blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.colorBlendOp = VK_BLEND_OP_ADD;
        blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blend.alphaBlendOp = VK_BLEND_OP_ADD;
        blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                               VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1;
        cb.pAttachments = &blend;

        VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        ds.dynamicStateCount = 2;
        ds.pDynamicStates = dyn;

        VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(float) * 2};
        VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pli.setLayoutCount = 1;
        pli.pSetLayouts = &m_setLayout;
        pli.pushConstantRangeCount = 1;
        pli.pPushConstantRanges = &pcr;
        VK_TRY(vkCreatePipelineLayout(m_dev, &pli, nullptr, &m_pipelineLayout));

        // dynamic rendering
        VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachmentFormats = &colorFormat;

        VkGraphicsPipelineCreateInfo gp{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        gp.pNext = &rendering;
        gp.stageCount = 2;
        gp.pStages = stages;
        gp.pVertexInputState = &vi;
        gp.pInputAssemblyState = &ia;
        gp.pViewportState = &vp;
        gp.pRasterizationState = &rs;
        gp.pMultisampleState = &ms;
        gp.pColorBlendState = &cb;
        gp.pDynamicState = &ds;
        gp.layout = m_pipelineLayout;
        gp.renderPass = VK_NULL_HANDLE;

        VkResult r = vkCreateGraphicsPipelines(m_dev, VK_NULL_HANDLE, 1, &gp, nullptr, &m_pipeline);
        vkDestroyShaderModule(m_dev, vert, nullptr);
        vkDestroyShaderModule(m_dev, frag, nullptr);
        if (r != VK_SUCCESS) {
            std::cerr << "[scribe-vk] vkCreateGraphicsPipelines failed (" << r << ")" << std::endl;
            return false;
        }
        return true;
    }

    // font atlas

    bool UIRenderer::uploadFontAtlas(const FontLoader& font) {
        const uint32_t w = static_cast<uint32_t>(font.getAtlasWidth());
        const uint32_t h = static_cast<uint32_t>(font.getAtlasHeight());
        const auto& pixels = font.getAtlasBitmap();
        if (pixels.size() < static_cast<size_t>(w) * h) {
            std::cerr << "[scribe-vk] atlas bitmap is empty or too small" << std::endl;
            return false;
        }

        vkDeviceWaitIdle(m_dev);
        destroyAtlas();

        // staging
        Buffer staging;
        if (!createBuffer(static_cast<VkDeviceSize>(w) * h, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                          staging, true)) return false;
        std::memcpy(staging.mapped, pixels.data(), static_cast<size_t>(w) * h);

        // image
        VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ii.imageType = VK_IMAGE_TYPE_2D;
        ii.format = VK_FORMAT_R8_UNORM;
        ii.extent = {w, h, 1};
        ii.mipLevels = 1;
        ii.arrayLayers = 1;
        ii.samples = VK_SAMPLE_COUNT_1_BIT;
        ii.tiling = VK_IMAGE_TILING_OPTIMAL;
        ii.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        VK_TRY(vkCreateImage(m_dev, &ii, nullptr, &m_atlasImage));

        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(m_dev, m_atlasImage, &req);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = findMemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        VK_TRY(vkAllocateMemory(m_dev, &ai, nullptr, &m_atlasMemory));
        VK_TRY(vkBindImageMemory(m_dev, m_atlasImage, m_atlasMemory, 0));

        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = m_atlasImage;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = VK_FORMAT_R8_UNORM;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VK_TRY(vkCreateImageView(m_dev, &vi, nullptr, &m_atlasView));

        // copy
        VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cai.commandPool = m_uploadPool;
        cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cai.commandBufferCount = 1;
        VkCommandBuffer cmd;
        VK_TRY(vkAllocateCommandBuffers(m_dev, &cai, &cmd));

        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VK_TRY(vkBeginCommandBuffer(cmd, &bi));

        imageBarrier(cmd, m_atlasImage,
                     VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     VK_PIPELINE_STAGE_2_NONE, 0,
                     VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);

        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {w, h, 1};
        vkCmdCopyBufferToImage(cmd, staging.buffer, m_atlasImage,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

        imageBarrier(cmd, m_atlasImage,
                     VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                     VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                     VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);

        VK_TRY(vkEndCommandBuffer(cmd));

        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd;
        VK_TRY(vkQueueSubmit(m_queue, 1, &si, VK_NULL_HANDLE));
        VK_TRY(vkQueueWaitIdle(m_queue));

        vkFreeCommandBuffers(m_dev, m_uploadPool, 1, &cmd);
        destroyBuffer(staging);

        // point the descriptor at the new atlas
        VkDescriptorImageInfo img{m_sampler, m_atlasView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = m_descSet;
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &img;
        vkUpdateDescriptorSets(m_dev, 1, &write, 0, nullptr);

        return true;
    }

    // per-frame

    void UIRenderer::record(VkCommandBuffer cmd, uint32_t frameIndex,
                            const DrawList& drawList, VkExtent2D extent) {
        const std::vector<UIVertex>& vertices = drawList.vertices();
        const std::vector<UIIndex>& indices = drawList.indices();
        if (!m_pipeline || !m_atlasView || vertices.empty() || indices.empty()) return;

        FrameBuffers& fb = m_frames[frameIndex % m_frames.size()];

        uint32_t vCount = static_cast<uint32_t>(vertices.size());
        uint32_t iCount = static_cast<uint32_t>(indices.size());
        if (vCount > m_maxVertices || iCount > m_maxIndices) {
            if (!m_warnedOverflow) {
                std::cerr << "[scribe-vk] ui geometry exceeds buffer caps (" << vCount << " verts, "
                          << iCount << " indices), dropping the rest" << std::endl;
                m_warnedOverflow = true;
            }
            // cut on whole-quad boundariy
            vCount = std::min(vCount, m_maxVertices);
            iCount = std::min(iCount, m_maxIndices) / 6 * 6;
        }

        std::memcpy(fb.vertex.mapped, vertices.data(), sizeof(UIVertex) * vCount);
        std::memcpy(fb.index.mapped, indices.data(), sizeof(UIIndex) * iCount);

        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipeline);

        VkViewport viewport{0.0f, 0.0f, static_cast<float>(extent.width),
                            static_cast<float>(extent.height), 0.0f, 1.0f};
        vkCmdSetViewport(cmd, 0, 1, &viewport);

        const float screen[2] = {static_cast<float>(extent.width), static_cast<float>(extent.height)};
        vkCmdPushConstants(cmd, m_pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(screen), screen);

        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_pipelineLayout,
                                0, 1, &m_descSet, 0, nullptr);

        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &fb.vertex.buffer, &offset);
        vkCmdBindIndexBuffer(cmd, fb.index.buffer, 0, VK_INDEX_TYPE_UINT32);

        const int32_t W = static_cast<int32_t>(extent.width);
        const int32_t H = static_cast<int32_t>(extent.height);

        for (const DrawCmd& c : drawList.commands()) {
            if (c.indexOffset >= iCount) break;
            const uint32_t count = std::min(c.indexCount, iCount - c.indexOffset);

            // clip rect
            const int32_t x0 = std::clamp(static_cast<int32_t>(std::floor(c.clip.pos.x)), 0, W);
            const int32_t y0 = std::clamp(static_cast<int32_t>(std::floor(c.clip.pos.y)), 0, H);
            const int32_t x1 = std::clamp(static_cast<int32_t>(std::ceil(c.clip.max().x)), 0, W);
            const int32_t y1 = std::clamp(static_cast<int32_t>(std::ceil(c.clip.max().y)), 0, H);
            if (x1 <= x0 || y1 <= y0) continue;

            VkRect2D scissor{{x0, y0}, {static_cast<uint32_t>(x1 - x0), static_cast<uint32_t>(y1 - y0)}};
            vkCmdSetScissor(cmd, 0, 1, &scissor);
            vkCmdDrawIndexed(cmd, count, 1, c.indexOffset, 0, 0);
        }
    }

    // teardown

    void UIRenderer::shutdown() {
        if (!m_dev) return;
        vkDeviceWaitIdle(m_dev);

        destroyAtlas();
        for (auto& f : m_frames) {
            destroyBuffer(f.vertex);
            destroyBuffer(f.index);
        }
        m_frames.clear();

        if (m_pipeline)       vkDestroyPipeline(m_dev, m_pipeline, nullptr);
        if (m_pipelineLayout) vkDestroyPipelineLayout(m_dev, m_pipelineLayout, nullptr);
        if (m_descPool)       vkDestroyDescriptorPool(m_dev, m_descPool, nullptr);
        if (m_setLayout)      vkDestroyDescriptorSetLayout(m_dev, m_setLayout, nullptr);
        if (m_sampler)        vkDestroySampler(m_dev, m_sampler, nullptr);
        if (m_uploadPool)     vkDestroyCommandPool(m_dev, m_uploadPool, nullptr);

        m_pipeline = VK_NULL_HANDLE;
        m_pipelineLayout = VK_NULL_HANDLE;
        m_descPool = VK_NULL_HANDLE;
        m_setLayout = VK_NULL_HANDLE;
        m_sampler = VK_NULL_HANDLE;
        m_uploadPool = VK_NULL_HANDLE;
        m_dev = VK_NULL_HANDLE;
    }

}