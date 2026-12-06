#include "GpuBackend.h"

// Vulkan 头必须先于 Skia 的 Vulkan 头引入，避免 SkiaVulkan.h 先引入 vulkan_core.h
#include <vulkan/vulkan.h>
#include <GLFW/glfw3.h>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

#include "skia/include/core/SkColorSpace.h"
#include "skia/include/core/SkSurfaceProps.h"
#include "skia/include/gpu/ganesh/GrBackendSurface.h"
#include "skia/include/gpu/ganesh/GrDirectContext.h"
#include "skia/include/gpu/ganesh/SkSurfaceGanesh.h"
#include "skia/include/gpu/ganesh/vk/GrVkBackendSemaphore.h"
#include "skia/include/gpu/ganesh/vk/GrVkBackendSurface.h"
#include "skia/include/gpu/ganesh/vk/GrVkDirectContext.h"
#include "skia/include/gpu/ganesh/vk/GrVkTypes.h"
#include "skia/include/gpu/vk/VulkanBackendContext.h"
#include "skia/include/gpu/vk/VulkanMutableTextureState.h"

// 新版 Skia 不再在 GrVkGpu 内部创建 VMA，内存分配器必须由调用方提供。
// 创建入口 VulkanMemoryAllocators::Make 只在私有头里声明（Skia 自己的
// example/VulkanBasic.cpp 和 tools/window/VulkanWindowContext.cpp 也是这样用的），
// 符号已从 libskia.a 导出，静态链接可以直接调用。
// ThreadSafe 枚举定义在 GpuTypesPriv.h，必须一并引入。
#include "skia/src/gpu/GpuTypesPriv.h"
#include "skia/src/gpu/vk/vulkanmemoryallocator/VulkanMemoryAllocatorPriv.h"

namespace {

class VulkanBackend final : public GpuBackend {
public:
    ~VulkanBackend() override { this->destroy(); }

    bool initialize(int width, int height, bool visible, bool needPresentSurface) override;
    GrDirectContext* grContext() const override { return fContext.get(); }
    bool setupExampleResources(const SkBitmap&, const DrawOptions&) override { return true; }
    SkSurface* beginFrame() override;
    void present() override;
    void destroy() override;
    const char* name() const override { return "vulkan"; }

private:
    bool createInstance();
    bool createSurface();
    bool pickPhysicalDevice();
    bool createDevice();
    bool createSwapchain(int width, int height);
    void destroySwapchain();
    bool recreateSwapchain();
    bool createSemaphore(VkSemaphore* semaphore);

    VkInstance fInstance = VK_NULL_HANDLE;
    VkPhysicalDevice fPhysicalDevice = VK_NULL_HANDLE;
    VkDevice fDevice = VK_NULL_HANDLE;
    VkQueue fQueue = VK_NULL_HANDLE;
    uint32_t fGraphicsQueueIndex = 0;
    sk_sp<GrDirectContext> fContext;

    bool fNeedPresentSurface = false;

    VkSurfaceKHR fSurface = VK_NULL_HANDLE;
    VkSwapchainKHR fSwapchain = VK_NULL_HANDLE;
    VkFormat fSwapchainFormat = VK_FORMAT_UNDEFINED;
    VkExtent2D fSwapchainExtent = {0, 0};
    uint32_t fImageCount = 0;
    std::vector<VkImage> fSwapchainImages;
    std::vector<sk_sp<SkSurface>> fSurfaces;
    std::vector<VkSemaphore> fRenderSemaphores;  // 数量 = fImageCount + 1
    uint32_t fBackbufferIndex = 0;
    int fCurrentImageIndex = -1;
    SkSurface* fCurrentSurface = nullptr;
    bool fFrameReady = false;
    bool fSwapchainOutOfDate = false;
};

bool VulkanBackend::initialize(int width, int height, bool visible, bool needPresentSurface) {
    if (!glfwVulkanSupported()) {
        spdlog::error("[{}:{}] GLFW reports no Vulkan support!", __FUNCTION__, __LINE__);
        return false;
    }

    fNeedPresentSurface = needPresentSurface;

    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    if (!visible) {
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    }
    fWindow = glfwCreateWindow(width, height, visible ? "Skia Display" : "vulkan (headless)",
                               nullptr, nullptr);
    if (!fWindow) {
        spdlog::critical("[{}:{}] Failed to create GLFW window", __FUNCTION__, __LINE__);
        return false;
    }

    if (!this->createInstance()) {
        return false;
    }
    if (fNeedPresentSurface && !this->createSurface()) {
        return false;
    }
    if (!this->pickPhysicalDevice() || !this->createDevice()) {
        return false;
    }

    skgpu::VulkanBackendContext backendContext;
    backendContext.fInstance = fInstance;
    backendContext.fPhysicalDevice = fPhysicalDevice;
    backendContext.fDevice = fDevice;
    backendContext.fQueue = fQueue;
    backendContext.fGraphicsQueueIndex = fGraphicsQueueIndex;
    backendContext.fMaxAPIVersion = VK_API_VERSION_1_1;
    backendContext.fGetProc = [](const char* name, VkInstance instance,
                                 VkDevice device) -> PFN_vkVoidFunction {
        if (device != VK_NULL_HANDLE) {
            return vkGetDeviceProcAddr(device, name);
        }
        return vkGetInstanceProcAddr(instance, name);
    };
    // fVkExtensions / fDeviceFeatures 留空时 Skia 仍会走默认路径（不启用额外特性）。
    // 但 fMemoryAllocator 例外：新版 Skia 删掉了内部兜底，缺失会直接 abort，必须显式提供。
    backendContext.fMemoryAllocator = skgpu::VulkanMemoryAllocators::Make(
            backendContext, skgpu::ThreadSafe::kNo);
    if (!backendContext.fMemoryAllocator) {
        spdlog::error("[{}:{}] failed to create Vulkan memory allocator (VMA)!",
                      __FUNCTION__, __LINE__);
        return false;
    }

    fContext = GrDirectContexts::MakeVulkan(backendContext);
    if (!fContext) {
        spdlog::error("[{}:{}] can not create Vulkan GrDirectContext!", __FUNCTION__, __LINE__);
        return false;
    }

    if (fNeedPresentSurface && !this->createSwapchain(width, height)) {
        return false;
    }
    return true;
}

bool VulkanBackend::createInstance() {
    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "Skia Ganesh Vulkan Backend";
    appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.pEngineName = "none";
    appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.apiVersion = VK_API_VERSION_1_1;

    uint32_t extensionCount = 0;
    const char** extensions = glfwGetRequiredInstanceExtensions(&extensionCount);
    if (!extensions) {
        // 没有窗口 surface 时允许为空，headless 渲染不需要实例扩展
        extensionCount = 0;
    }

    VkInstanceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &appInfo;
    createInfo.enabledExtensionCount = extensionCount;
    createInfo.ppEnabledExtensionNames = extensions;

    VkResult result = vkCreateInstance(&createInfo, nullptr, &fInstance);
    if (result != VK_SUCCESS) {
        spdlog::error("[{}:{}] vkCreateInstance failed, result={}", __FUNCTION__, __LINE__,
                      static_cast<int>(result));
        return false;
    }
    return true;
}

bool VulkanBackend::createSurface() {
    VkResult result = glfwCreateWindowSurface(fInstance, fWindow, nullptr, &fSurface);
    if (result != VK_SUCCESS) {
        spdlog::error("[{}:{}] glfwCreateWindowSurface failed, result={}", __FUNCTION__, __LINE__,
                      static_cast<int>(result));
        return false;
    }
    return true;
}

bool VulkanBackend::pickPhysicalDevice() {
    uint32_t deviceCount = 0;
    if (vkEnumeratePhysicalDevices(fInstance, &deviceCount, nullptr) != VK_SUCCESS ||
        deviceCount == 0) {
        spdlog::error("[{}:{}] no Vulkan physical device found!", __FUNCTION__, __LINE__);
        return false;
    }

    std::vector<VkPhysicalDevice> devices(deviceCount);
    vkEnumeratePhysicalDevices(fInstance, &deviceCount, devices.data());

    VkPhysicalDevice fallback = VK_NULL_HANDLE;
    uint32_t fallbackQueueIndex = 0;
    for (VkPhysicalDevice device : devices) {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(device, &props);

        uint32_t familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(device, &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(device, &familyCount, families.data());

        uint32_t graphicsIndex = UINT32_MAX;
        for (uint32_t i = 0; i < familyCount; ++i) {
            if (!(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) {
                continue;
            }
            if (fNeedPresentSurface) {
                VkBool32 presentSupported = VK_FALSE;
                VkResult res = vkGetPhysicalDeviceSurfaceSupportKHR(device, i, fSurface,
                                                                   &presentSupported);
                if (res != VK_SUCCESS || !presentSupported) {
                    continue;
                }
            }
            graphicsIndex = i;
            break;
        }
        if (graphicsIndex == UINT32_MAX) {
            continue;
        }

        if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
            fPhysicalDevice = device;
            fGraphicsQueueIndex = graphicsIndex;
            spdlog::info("[{}:{}] use Vulkan device: {}", __FUNCTION__, __LINE__, props.deviceName);
            return true;
        }
        if (fallback == VK_NULL_HANDLE) {
            fallback = device;
            fallbackQueueIndex = graphicsIndex;
        }
    }

    if (fallback == VK_NULL_HANDLE) {
        spdlog::error("[{}:{}] no Vulkan device with a graphics/present queue found!",
                      __FUNCTION__, __LINE__);
        return false;
    }

    fPhysicalDevice = fallback;
    fGraphicsQueueIndex = fallbackQueueIndex;
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(fPhysicalDevice, &props);
    spdlog::info("[{}:{}] use Vulkan device: {}", __FUNCTION__, __LINE__, props.deviceName);
    return true;
}

bool VulkanBackend::createDevice() {
    uint32_t extensionCount = 0;
    vkEnumerateDeviceExtensionProperties(fPhysicalDevice, nullptr, &extensionCount, nullptr);
    std::vector<VkExtensionProperties> available(extensionCount);
    vkEnumerateDeviceExtensionProperties(fPhysicalDevice, nullptr, &extensionCount, available.data());

    bool hasSwapchain = false;
    for (const auto& ext : available) {
        if (std::strcmp(ext.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) {
            hasSwapchain = true;
            break;
        }
    }
    if (fNeedPresentSurface && !hasSwapchain) {
        spdlog::error("[{}:{}] device does not support {}!", __FUNCTION__, __LINE__,
                      VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        return false;
    }

    float priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo{};
    queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queueInfo.queueFamilyIndex = fGraphicsQueueIndex;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;

    VkPhysicalDeviceFeatures features{};
    const char* deviceExtensions[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    VkDeviceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    createInfo.queueCreateInfoCount = 1;
    createInfo.pQueueCreateInfos = &queueInfo;
    createInfo.pEnabledFeatures = &features;
    if (hasSwapchain) {
        createInfo.enabledExtensionCount = 1;
        createInfo.ppEnabledExtensionNames = deviceExtensions;
    }

    VkResult result = vkCreateDevice(fPhysicalDevice, &createInfo, nullptr, &fDevice);
    if (result != VK_SUCCESS) {
        spdlog::error("[{}:{}] vkCreateDevice failed, result={}", __FUNCTION__, __LINE__,
                      static_cast<int>(result));
        return false;
    }

    vkGetDeviceQueue(fDevice, fGraphicsQueueIndex, 0, &fQueue);
    if (fQueue == VK_NULL_HANDLE) {
        spdlog::error("[{}:{}] can not get Vulkan graphics queue!", __FUNCTION__, __LINE__);
        return false;
    }
    return true;
}

bool VulkanBackend::createSemaphore(VkSemaphore* semaphore) {
    VkSemaphoreCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    VkResult result = vkCreateSemaphore(fDevice, &info, nullptr, semaphore);
    if (result != VK_SUCCESS) {
        spdlog::error("[{}:{}] vkCreateSemaphore failed, result={}", __FUNCTION__, __LINE__,
                      static_cast<int>(result));
        return false;
    }
    return true;
}

bool VulkanBackend::createSwapchain(int width, int height) {
    VkSurfaceCapabilitiesKHR caps{};
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(fPhysicalDevice, fSurface, &caps) != VK_SUCCESS) {
        spdlog::error("[{}:{}] can not query surface capabilities!", __FUNCTION__, __LINE__);
        return false;
    }

    uint32_t formatCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(fPhysicalDevice, fSurface, &formatCount, nullptr);
    if (formatCount == 0) {
        spdlog::error("[{}:{}] surface has no formats!", __FUNCTION__, __LINE__);
        return false;
    }
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(fPhysicalDevice, fSurface, &formatCount, formats.data());

    VkExtent2D extent = caps.currentExtent;
    if (extent.width == UINT32_MAX) {
        extent.width = std::clamp(static_cast<uint32_t>(width),
                                  caps.minImageExtent.width, caps.maxImageExtent.width);
        extent.height = std::clamp(static_cast<uint32_t>(height),
                                   caps.minImageExtent.height, caps.maxImageExtent.height);
    }

    uint32_t imageCount = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && imageCount > caps.maxImageCount) {
        imageCount = caps.maxImageCount;
    }

    VkImageUsageFlags usageFlags = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_SRC_BIT) {
        usageFlags |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    }
    if (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) {
        usageFlags |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    }

    VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)) {
        if (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR) {
            compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
        } else {
            spdlog::error("[{}:{}] surface supports neither OPAQUE nor INHERIT composite alpha!",
                          __FUNCTION__, __LINE__);
            return false;
        }
    }

    // 优先 UNORM，保持与 GL 路径（GL_RGBA8 + 无色空间）一致；没有 UNORM 时退回 sRGB。
    struct FormatChoice {
        VkFormat format;
        SkColorType colorType;
        bool srgb;
    };
    const FormatChoice candidates[] = {
        {VK_FORMAT_B8G8R8A8_UNORM, kBGRA_8888_SkColorType, false},
        {VK_FORMAT_R8G8B8A8_UNORM, kRGBA_8888_SkColorType, false},
        {VK_FORMAT_B8G8R8A8_SRGB,  kBGRA_8888_SkColorType, true},
        {VK_FORMAT_R8G8B8A8_SRGB,  kRGBA_8888_SkColorType, true},
    };

    FormatChoice chosen{};
    bool found = false;
    for (const auto& candidate : candidates) {
        for (const auto& surfaceFormat : formats) {
            if (surfaceFormat.format == candidate.format) {
                chosen = candidate;
                found = true;
                break;
            }
        }
        if (found) {
            break;
        }
    }
    if (!found) {
        spdlog::error("[{}:{}] no supported swapchain format found!", __FUNCTION__, __LINE__);
        return false;
    }

    VkSwapchainCreateInfoKHR createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    createInfo.surface = fSurface;
    createInfo.minImageCount = imageCount;
    createInfo.imageFormat = chosen.format;
    createInfo.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    createInfo.imageExtent = extent;
    createInfo.imageArrayLayers = 1;
    createInfo.imageUsage = usageFlags;
    createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    createInfo.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    createInfo.compositeAlpha = compositeAlpha;
    createInfo.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    createInfo.clipped = VK_TRUE;
    createInfo.oldSwapchain = VK_NULL_HANDLE;

    VkResult result = vkCreateSwapchainKHR(fDevice, &createInfo, nullptr, &fSwapchain);
    if (result != VK_SUCCESS) {
        spdlog::error("[{}:{}] vkCreateSwapchainKHR failed, result={}", __FUNCTION__, __LINE__,
                      static_cast<int>(result));
        fSwapchain = VK_NULL_HANDLE;
        return false;
    }

    vkGetSwapchainImagesKHR(fDevice, fSwapchain, &fImageCount, nullptr);
    if (fImageCount == 0) {
        spdlog::error("[{}:{}] swapchain has no images!", __FUNCTION__, __LINE__);
        this->destroySwapchain();
        return false;
    }
    fSwapchainImages.resize(fImageCount);
    vkGetSwapchainImagesKHR(fDevice, fSwapchain, &fImageCount, fSwapchainImages.data());

    fSwapchainFormat = chosen.format;
    fSwapchainExtent = extent;

    sk_sp<SkColorSpace> colorSpace = chosen.srgb ? SkColorSpace::MakeSRGB() : nullptr;
    SkSurfaceProps surfaceProps;
    fSurfaces.clear();
    fSurfaces.reserve(fImageCount);
    for (uint32_t i = 0; i < fImageCount; ++i) {
        GrVkImageInfo imageInfo;
        imageInfo.fImage = fSwapchainImages[i];
        imageInfo.fAlloc = skgpu::VulkanAlloc();
        imageInfo.fImageTiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.fImageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        imageInfo.fFormat = chosen.format;
        imageInfo.fImageUsageFlags = usageFlags;
        imageInfo.fSampleCount = 1;
        imageInfo.fLevelCount = 1;
        imageInfo.fCurrentQueueFamily = fGraphicsQueueIndex;
        imageInfo.fProtected = skgpu::Protected::kNo;
        imageInfo.fSharingMode = VK_SHARING_MODE_EXCLUSIVE;

        GrBackendRenderTarget renderTarget =
            GrBackendRenderTargets::MakeVk(extent.width, extent.height, imageInfo);
        sk_sp<SkSurface> surface = SkSurfaces::WrapBackendRenderTarget(
            fContext.get(),
            renderTarget,
            kTopLeft_GrSurfaceOrigin,
            chosen.colorType,
            colorSpace,
            &surfaceProps);
        if (!surface) {
            spdlog::error("[{}:{}] can not wrap swapchain image {} as SkSurface!",
                          __FUNCTION__, __LINE__, i);
            this->destroySwapchain();
            return false;
        }
        fSurfaces.push_back(std::move(surface));
    }

    // 每个 backbuffer 槽位一个 render-finished 信号量，多一个槽位避免过早起用
    fRenderSemaphores.assign(fImageCount + 1, VK_NULL_HANDLE);
    for (auto& semaphore : fRenderSemaphores) {
        if (!this->createSemaphore(&semaphore)) {
            this->destroySwapchain();
            return false;
        }
    }

    fBackbufferIndex = fImageCount;  // 先自增，第一帧落在 0
    fCurrentImageIndex = -1;
    fCurrentSurface = nullptr;
    fFrameReady = false;
    fSwapchainOutOfDate = false;

    spdlog::info("[{}:{}] swapchain: {}x{}, format={}, images={}", __FUNCTION__, __LINE__,
                 extent.width, extent.height, static_cast<int>(chosen.format), fImageCount);
    return true;
}

void VulkanBackend::destroySwapchain() {
    fCurrentSurface = nullptr;
    fFrameReady = false;
    fCurrentImageIndex = -1;

    // Skia 的 surface 引用 swapchain image，必须先释放
    fSurfaces.clear();

    if (fDevice != VK_NULL_HANDLE) {
        for (VkSemaphore semaphore : fRenderSemaphores) {
            if (semaphore != VK_NULL_HANDLE) {
                vkDestroySemaphore(fDevice, semaphore, nullptr);
            }
        }
    }
    fRenderSemaphores.clear();

    if (fSwapchain != VK_NULL_HANDLE && fDevice != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(fDevice, fSwapchain, nullptr);
    }
    fSwapchain = VK_NULL_HANDLE;
    fSwapchainImages.clear();
    fImageCount = 0;
}

bool VulkanBackend::recreateSwapchain() {
    if (fDevice == VK_NULL_HANDLE || fSurface == VK_NULL_HANDLE) {
        return false;
    }
    vkDeviceWaitIdle(fDevice);
    this->destroySwapchain();

    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(fWindow, &width, &height);
    if (width <= 0 || height <= 0) {
        // 窗口最小化，下一帧再试
        return false;
    }
    return this->createSwapchain(width, height);
}

SkSurface* VulkanBackend::beginFrame() {
    if (fSurface == VK_NULL_HANDLE) {
        return nullptr;
    }
    if (fSwapchain == VK_NULL_HANDLE) {
        // 上次创建失败或窗口最小化后恢复，重试一次
        if (!this->recreateSwapchain()) {
            return nullptr;
        }
    }

    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(fWindow, &width, &height);
    if (fSwapchainOutOfDate ||
        static_cast<uint32_t>(width) != fSwapchainExtent.width ||
        static_cast<uint32_t>(height) != fSwapchainExtent.height) {
        if (!this->recreateSwapchain()) {
            return nullptr;
        }
    }

    ++fBackbufferIndex;
    if (fBackbufferIndex >= fRenderSemaphores.size()) {
        fBackbufferIndex = 0;
    }

    VkSemaphore imageAvailable = VK_NULL_HANDLE;
    if (!this->createSemaphore(&imageAvailable)) {
        return nullptr;
    }

    uint32_t imageIndex = 0;
    VkResult result = vkAcquireNextImageKHR(fDevice, fSwapchain, UINT64_MAX, imageAvailable,
                                            VK_NULL_HANDLE, &imageIndex);
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
        vkDestroySemaphore(fDevice, imageAvailable, nullptr);
        if (!this->recreateSwapchain()) {
            return nullptr;
        }
        if (!this->createSemaphore(&imageAvailable)) {
            return nullptr;
        }
        result = vkAcquireNextImageKHR(fDevice, fSwapchain, UINT64_MAX, imageAvailable,
                                       VK_NULL_HANDLE, &imageIndex);
    }
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
        vkDestroySemaphore(fDevice, imageAvailable, nullptr);
        spdlog::error("[{}:{}] vkAcquireNextImageKHR failed, result={}", __FUNCTION__, __LINE__,
                      static_cast<int>(result));
        return nullptr;
    }
    if (result == VK_SUBOPTIMAL_KHR) {
        fSwapchainOutOfDate = true;
    }
    if (imageIndex >= fSurfaces.size()) {
        vkDestroySemaphore(fDevice, imageAvailable, nullptr);
        spdlog::error("[{}:{}] acquired image index {} out of range!", __FUNCTION__, __LINE__,
                      imageIndex);
        return nullptr;
    }

    SkSurface* surface = fSurfaces[imageIndex].get();
    GrBackendSemaphore waitSemaphore = GrBackendSemaphores::MakeVk(imageAvailable);
    if (!surface->wait(1, &waitSemaphore)) {
        // Skia 不会等待时信号量仍归调用方所有，必须自己销毁
        vkDestroySemaphore(fDevice, imageAvailable, nullptr);
        spdlog::warn("[{}:{}] Skia refused to wait on the acquire semaphore, skip frame",
                     __FUNCTION__, __LINE__);
        return nullptr;
    }

    fCurrentImageIndex = static_cast<int>(imageIndex);
    fCurrentSurface = surface;
    fFrameReady = true;
    return surface;
}

void VulkanBackend::present() {
    if (!fFrameReady || fCurrentSurface == nullptr || fSwapchain == VK_NULL_HANDLE) {
        return;
    }
    fFrameReady = false;

    GrBackendSemaphore signalSemaphore =
        GrBackendSemaphores::MakeVk(fRenderSemaphores[fBackbufferIndex]);
    GrFlushInfo flushInfo;
    flushInfo.fNumSemaphores = 1;
    flushInfo.fSignalSemaphores = &signalSemaphore;

    skgpu::MutableTextureState presentState =
        skgpu::MutableTextureStates::MakeVulkan(VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, fGraphicsQueueIndex);
    GrSemaphoresSubmitted submitted = fContext->flush(fCurrentSurface, flushInfo, &presentState);
    fContext->submit();

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &fSwapchain;
    uint32_t imageIndex = static_cast<uint32_t>(fCurrentImageIndex);
    presentInfo.pImageIndices = &imageIndex;

    if (submitted == GrSemaphoresSubmitted::kYes) {
        presentInfo.waitSemaphoreCount = 1;
        presentInfo.pWaitSemaphores = &fRenderSemaphores[fBackbufferIndex];
    } else {
        // 没有提交信号量时不能等待它，否则会永久阻塞
        vkQueueWaitIdle(fQueue);
    }

    VkResult result = vkQueuePresentKHR(fQueue, &presentInfo);
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
        fSwapchainOutOfDate = true;
    } else if (result != VK_SUCCESS) {
        spdlog::error("[{}:{}] vkQueuePresentKHR failed, result={}", __FUNCTION__, __LINE__,
                      static_cast<int>(result));
    }

    fCurrentSurface = nullptr;
    fCurrentImageIndex = -1;
}

void VulkanBackend::destroy() {
    if (fDevice != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(fDevice);
    }

    // swapchain surface 引用 GrDirectContext，必须先于 context 释放
    this->destroySwapchain();
    fContext.reset();

    if (fDevice != VK_NULL_HANDLE) {
        vkDestroyDevice(fDevice, nullptr);
        fDevice = VK_NULL_HANDLE;
        fQueue = VK_NULL_HANDLE;
    }
    if (fSurface != VK_NULL_HANDLE && fInstance != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(fInstance, fSurface, nullptr);
        fSurface = VK_NULL_HANDLE;
    }
    if (fInstance != VK_NULL_HANDLE) {
        vkDestroyInstance(fInstance, nullptr);
        fInstance = VK_NULL_HANDLE;
    }
    fPhysicalDevice = VK_NULL_HANDLE;

    if (fWindow) {
        glfwDestroyWindow(fWindow);
        fWindow = nullptr;
    }
}

}  // namespace

std::unique_ptr<GpuBackend> createVulkanBackend() {
    return std::make_unique<VulkanBackend>();
}
