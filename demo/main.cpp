#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <vulkan/vulkan.h>

#include "scribe/ui_manager.hpp"
#include "scribe/ui_button.hpp"
#include "scribe/ui_input_box.hpp"
#include "scribe/ui_theme.hpp"
#include "scribe_vulkan.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#define VK_CHECK(expr)                                                              \
    do {                                                                            \
        VkResult r_ = (expr);                                                       \
        if (r_ != VK_SUCCESS) {                                                     \
            std::fprintf(stderr, "vulkan error %d at %s:%d\n", (int)r_, __FILE__, __LINE__); \
            std::exit(1);                                                           \
        }                                                                           \
    } while (0)

namespace {

    constexpr uint32_t kFramesInFlight = 2;

    struct Frame {
        VkCommandBuffer cmd{};
        VkSemaphore imageAvailable{};
        VkFence fence{};
    };

    struct Gfx {
        SDL_Window* window{};
        VkInstance instance{};
        VkSurfaceKHR surface{};
        VkPhysicalDevice phys{};
        VkDevice device{};
        VkQueue queue{};
        uint32_t family{};

        VkSwapchainKHR swapchain{};
        VkFormat format{};
        VkExtent2D extent{};
        std::vector<VkImage> images;
        std::vector<VkImageView> views;
        std::vector<VkSemaphore> renderDone;

        VkCommandPool pool{};
        Frame frames[kFramesInFlight]{};
    };

    void createInstance(Gfx& g) {
        Uint32 extCount = 0;
        const char* const* sdlExts = SDL_Vulkan_GetInstanceExtensions(&extCount);
        std::vector<const char*> exts(sdlExts, sdlExts + extCount);

        std::vector<const char*> layers;
        uint32_t layerCount = 0;
        vkEnumerateInstanceLayerProperties(&layerCount, nullptr);
        std::vector<VkLayerProperties> avail(layerCount);
        vkEnumerateInstanceLayerProperties(&layerCount, avail.data());
        for (auto& l : avail) {
            if (std::strcmp(l.layerName, "VK_LAYER_KHRONOS_validation") == 0) {
                layers.push_back("VK_LAYER_KHRONOS_validation");
                std::printf("[demo] validation layer enabled\n");
            }
        }

        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName = "scribe demo";
        app.apiVersion = VK_API_VERSION_1_3;

        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ci.pApplicationInfo = &app;
        ci.enabledExtensionCount = static_cast<uint32_t>(exts.size());
        ci.ppEnabledExtensionNames = exts.data();
        ci.enabledLayerCount = static_cast<uint32_t>(layers.size());
        ci.ppEnabledLayerNames = layers.data();
        VK_CHECK(vkCreateInstance(&ci, nullptr, &g.instance));

        if (!SDL_Vulkan_CreateSurface(g.window, g.instance, nullptr, &g.surface)) {
            std::fprintf(stderr, "SDL_Vulkan_CreateSurface failed: %s\n", SDL_GetError());
            std::exit(1);
        }
    }

    void pickDeviceAndCreate(Gfx& g) {
        uint32_t n = 0;
        vkEnumeratePhysicalDevices(g.instance, &n, nullptr);
        std::vector<VkPhysicalDevice> devs(n);
        vkEnumeratePhysicalDevices(g.instance, &n, devs.data());

        int bestScore = -1;
        for (auto d : devs) {
            VkPhysicalDeviceProperties props;
            vkGetPhysicalDeviceProperties(d, &props);
            if (props.apiVersion < VK_API_VERSION_1_3) continue;

            uint32_t qn = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, nullptr);
            std::vector<VkQueueFamilyProperties> qs(qn);
            vkGetPhysicalDeviceQueueFamilyProperties(d, &qn, qs.data());

            for (uint32_t i = 0; i < qn; ++i) {
                VkBool32 present = VK_FALSE;
                vkGetPhysicalDeviceSurfaceSupportKHR(d, i, g.surface, &present);
                if ((qs[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) {
                    int score = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 1000 : 1;
                    if (score > bestScore) {
                        bestScore = score;
                        g.phys = d;
                        g.family = i;
                    }
                    break;
                }
            }
        }
        if (!g.phys) {
            std::fprintf(stderr, "no Vulkan 1.3 GPU with graphics+present found\n");
            std::exit(1);
        }

        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(g.phys, &props);
        std::printf("[demo] gpu: %s\n", props.deviceName);

        float prio = 1.0f;
        VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        qi.queueFamilyIndex = g.family;
        qi.queueCount = 1;
        qi.pQueuePriorities = &prio;

        VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        f13.dynamicRendering = VK_TRUE;
        f13.synchronization2 = VK_TRUE;

        const char* devExts[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
        VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        di.pNext = &f13;
        di.queueCreateInfoCount = 1;
        di.pQueueCreateInfos = &qi;
        di.enabledExtensionCount = 1;
        di.ppEnabledExtensionNames = devExts;
        VK_CHECK(vkCreateDevice(g.phys, &di, nullptr, &g.device));
        vkGetDeviceQueue(g.device, g.family, 0, &g.queue);
    }

    void destroySwapchainViews(Gfx& g) {
        for (auto v : g.views) vkDestroyImageView(g.device, v, nullptr);
        for (auto s : g.renderDone) vkDestroySemaphore(g.device, s, nullptr);
        g.views.clear();
        g.renderDone.clear();
    }

    bool createSwapchain(Gfx& g) {
        VkSurfaceCapabilitiesKHR caps;
        VK_CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g.phys, g.surface, &caps));

        VkExtent2D extent = caps.currentExtent;
        if (extent.width == UINT32_MAX) {
            int w = 0, h = 0;
            SDL_GetWindowSizeInPixels(g.window, &w, &h);
            extent.width = std::clamp<uint32_t>(w, caps.minImageExtent.width, caps.maxImageExtent.width);
            extent.height = std::clamp<uint32_t>(h, caps.minImageExtent.height, caps.maxImageExtent.height);
        }
        if (extent.width == 0 || extent.height == 0) return false;

        uint32_t fn = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR(g.phys, g.surface, &fn, nullptr);
        std::vector<VkSurfaceFormatKHR> formats(fn);
        vkGetPhysicalDeviceSurfaceFormatsKHR(g.phys, g.surface, &fn, formats.data());

        VkSurfaceFormatKHR chosen = formats[0];
        for (auto& f : formats) {
            if (f.format == VK_FORMAT_B8G8R8A8_SRGB && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                chosen = f;
                break;
            }
        }

        uint32_t imageCount = caps.minImageCount + 1;
        if (caps.maxImageCount > 0) imageCount = std::min(imageCount, caps.maxImageCount);

        VkSwapchainKHR old = g.swapchain;

        VkSwapchainCreateInfoKHR sc{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        sc.surface = g.surface;
        sc.minImageCount = imageCount;
        sc.imageFormat = chosen.format;
        sc.imageColorSpace = chosen.colorSpace;
        sc.imageExtent = extent;
        sc.imageArrayLayers = 1;
        sc.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        sc.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        sc.preTransform = caps.currentTransform;
        sc.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        sc.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        sc.clipped = VK_TRUE;
        sc.oldSwapchain = old;
        VK_CHECK(vkCreateSwapchainKHR(g.device, &sc, nullptr, &g.swapchain));
        if (old) vkDestroySwapchainKHR(g.device, old, nullptr);

        g.format = chosen.format;
        g.extent = extent;

        uint32_t n = 0;
        vkGetSwapchainImagesKHR(g.device, g.swapchain, &n, nullptr);
        g.images.resize(n);
        vkGetSwapchainImagesKHR(g.device, g.swapchain, &n, g.images.data());

        g.views.resize(n);
        g.renderDone.resize(n);
        for (uint32_t i = 0; i < n; ++i) {
            VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vi.image = g.images[i];
            vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
            vi.format = g.format;
            vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            VK_CHECK(vkCreateImageView(g.device, &vi, nullptr, &g.views[i]));

            VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            VK_CHECK(vkCreateSemaphore(g.device, &si, nullptr, &g.renderDone[i]));
        }
        return true;
    }

    void createFrames(Gfx& g) {
        VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pi.queueFamilyIndex = g.family;
        VK_CHECK(vkCreateCommandPool(g.device, &pi, nullptr, &g.pool));

        for (auto& f : g.frames) {
            VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
            ai.commandPool = g.pool;
            ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            ai.commandBufferCount = 1;
            VK_CHECK(vkAllocateCommandBuffers(g.device, &ai, &f.cmd));

            VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            VK_CHECK(vkCreateSemaphore(g.device, &si, nullptr, &f.imageAvailable));

            VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
            fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            VK_CHECK(vkCreateFence(g.device, &fi, nullptr, &f.fence));
        }
    }

    void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to,
                    VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
                    VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess) {
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = srcStage;
        b.srcAccessMask = srcAccess;
        b.dstStageMask = dstStage;
        b.dstAccessMask = dstAccess;
        b.oldLayout = from;
        b.newLayout = to;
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

int main(int argc, char** argv) {
    const char* fontPath = argc > 1 ? argv[1] : "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf";

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    Gfx g;
    g.window = SDL_CreateWindow("scribe demo", 1280, 720, SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
    if (!g.window) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return 1;
    }

    createInstance(g);
    pickDeviceAndCreate(g);
    createSwapchain(g);
    createFrames(g);

    // scribe
    scribe::vk::UIRenderer uiRenderer;
    {
        scribe::vk::UIRendererCreateInfo ci;
        ci.physicalDevice = g.phys;
        ci.device = g.device;
        ci.queue = g.queue;
        ci.queueFamily = g.family;
        ci.colorFormat = g.format;
        ci.framesInFlight = kFramesInFlight;
        if (!uiRenderer.init(ci)) return 1;
    }

    scribe::UIManager ui;
    ui.init(static_cast<float>(g.extent.width), static_cast<float>(g.extent.height));
    if (!ui.loadFont("default", fontPath, 16.0f)) {
        std::fprintf(stderr, "could not load font '%s' (pass a .ttf as argv[1])\n", fontPath);
        return 1;
    }
    auto font = ui.getFont("default");
    if (!uiRenderer.uploadFontAtlas(*font)) return 1;

    // demo widgets
    auto root = ui.getRootElement();

    auto panel = std::make_shared<scribe::UIElement>("Panel", glm::vec2(40, 40), glm::vec2(360, 220));
    panel->setDrawsBackground(true);
    panel->setColor(scribe::theme::header);
    panel->setCornerRadius(5.0f);
    root->addChild(panel);

    auto input = std::make_shared<scribe::UIInputBox>("Input", glm::vec2(20, 74), glm::vec2(140, 26), 1.0f);
    input->setCornerRadius(5.0f);
    input->setFontLoader(font);
    input->setOnValueChanged([](float v) { std::printf("[demo] value = %.3f\n", v); });
    panel->addChild(input);

    auto nameBox = std::make_shared<scribe::UIInputBox>("Name", glm::vec2(180, 74), glm::vec2(160, 26),
                                                    std::string("flint studio"));
    nameBox->setCornerRadius(5.0f);
    nameBox->setFontLoader(font);
    nameBox->setOnTextChanged([](const std::string& s) { std::printf("[demo] name = %s\n", s.c_str()); });
    panel->addChild(nameBox);

    auto pill = std::make_shared<scribe::UIElement>("Pill", glm::vec2(20, 120), glm::vec2(320, 24));
    pill->setDrawsBackground(true);
    pill->setColor(scribe::theme::selection);
    pill->setCornerRadius(5.0f);
    panel->addChild(pill);

    auto button = std::make_shared<scribe::UIButton>(
    "Button", glm::vec2(20, 20), glm::vec2(140, 34), "Click me",
    [pill, on = false]() mutable {
        on = !on;
        pill->setColor(on ? scribe::theme::accent : scribe::theme::selection);
    });
    button->setDrawsBackground(true);
    button->setColor(scribe::theme::accent);
    button->setCornerRadius(5.0f);
    button->setFontLoader(font);
    panel->addChild(button);

    auto clipBox = std::make_shared<scribe::UIElement>("ClipBox", glm::vec2(20, 160), glm::vec2(320, 40));
    clipBox->setDrawsBackground(true);
    clipBox->setColor(scribe::theme::field);
    clipBox->setCornerRadius(5.0f);
    clipBox->setClipChildren(true);
    panel->addChild(clipBox);

    auto overflow = std::make_shared<scribe::UIElement>("Overflow", glm::vec2(10, 10), glm::vec2(500, 20));
    overflow->setDrawsBackground(true);
    overflow->setColor(scribe::theme::accent);
    overflow->setCornerRadius(5.0f);
    clipBox->addChild(overflow);

    auto top = std::make_shared<scribe::UIButton>(
    "Top", glm::vec2(110, 30), glm::vec2(100, 30), "Top",
    [] { std::printf("[demo] TOP button clicked\n"); });
    top->setDrawsBackground(true);
    top->setColor(scribe::theme::selection);
    top->setCornerRadius(5.0f);
    top->setFontLoader(font);
    panel->addChild(top);

    // main loop
    bool running = true;
    bool needsResize = false;
    uint32_t frameIdx = 0;
    uint64_t last = SDL_GetTicksNS();

    while (running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) running = false;
            if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) needsResize = true;
            ui.onEvent(e);
        }

        const uint64_t now = SDL_GetTicksNS();
        const float dt = static_cast<float>(now - last) * 1e-9f;
        last = now;
        ui.update(dt);

        if (needsResize) {
            vkDeviceWaitIdle(g.device);
            destroySwapchainViews(g);
            if (!createSwapchain(g)) {
                SDL_Delay(50);
                continue;
            }
            ui.setScreenSize(static_cast<float>(g.extent.width), static_cast<float>(g.extent.height));
            needsResize = false;
        }

        ui.rebuildGeometry();

        Frame& f = g.frames[frameIdx];
        vkWaitForFences(g.device, 1, &f.fence, VK_TRUE, UINT64_MAX);

        uint32_t imgIdx = 0;
        VkResult acq = vkAcquireNextImageKHR(g.device, g.swapchain, UINT64_MAX,
                                             f.imageAvailable, VK_NULL_HANDLE, &imgIdx);
        if (acq == VK_ERROR_OUT_OF_DATE_KHR) { needsResize = true; continue; }
        if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) VK_CHECK(acq);

        vkResetFences(g.device, 1, &f.fence);
        vkResetCommandBuffer(f.cmd, 0);

        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        VK_CHECK(vkBeginCommandBuffer(f.cmd, &bi));

        transition(f.cmd, g.images[imgIdx],
                   VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, 0,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = g.views[imgIdx];
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        color.clearValue.color = {{0.004f, 0.0045f, 0.0055f, 1.0f}};

        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, g.extent};
        ri.layerCount = 1;
        ri.colorAttachmentCount = 1;
        ri.pColorAttachments = &color;

        vkCmdBeginRendering(f.cmd, &ri);
        uiRenderer.record(f.cmd, frameIdx, ui.getDrawList(), g.extent);
        vkCmdEndRendering(f.cmd);

        transition(f.cmd, g.images[imgIdx],
                   VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_NONE, 0);

        VK_CHECK(vkEndCommandBuffer(f.cmd));

        VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.waitSemaphoreCount = 1;
        si.pWaitSemaphores = &f.imageAvailable;
        si.pWaitDstStageMask = &waitStage;
        si.commandBufferCount = 1;
        si.pCommandBuffers = &f.cmd;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &g.renderDone[imgIdx];
        VK_CHECK(vkQueueSubmit(g.queue, 1, &si, f.fence));

        VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        pi.waitSemaphoreCount = 1;
        pi.pWaitSemaphores = &g.renderDone[imgIdx];
        pi.swapchainCount = 1;
        pi.pSwapchains = &g.swapchain;
        pi.pImageIndices = &imgIdx;
        VkResult pr = vkQueuePresentKHR(g.queue, &pi);
        if (pr == VK_ERROR_OUT_OF_DATE_KHR || pr == VK_SUBOPTIMAL_KHR) needsResize = true;
        else if (pr != VK_SUCCESS) VK_CHECK(pr);

        frameIdx = (frameIdx + 1) % kFramesInFlight;
    }

    // cleanup
    vkDeviceWaitIdle(g.device);
    uiRenderer.shutdown();

    for (auto& f : g.frames) {
        vkDestroySemaphore(g.device, f.imageAvailable, nullptr);
        vkDestroyFence(g.device, f.fence, nullptr);
    }
    vkDestroyCommandPool(g.device, g.pool, nullptr);
    destroySwapchainViews(g);
    vkDestroySwapchainKHR(g.device, g.swapchain, nullptr);
    vkDestroyDevice(g.device, nullptr);
    SDL_Vulkan_DestroySurface(g.instance, g.surface, nullptr);
    vkDestroyInstance(g.instance, nullptr);
    SDL_DestroyWindow(g.window);
    SDL_Quit();
    return 0;
}