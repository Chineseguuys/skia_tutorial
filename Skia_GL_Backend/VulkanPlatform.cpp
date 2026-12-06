#include "VulkanPlatform.h"

#include <GLFW/glfw3.h>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cstring>
#include <vector>

VulkanPlatform::~VulkanPlatform() {
    this->destroy();
}

bool VulkanPlatform::initialize(int width, int height, bool visible, bool needPresentSurface) {
    if (!glfwVulkanSupported()) {
        spdlog::error("[{}:{}] GLFW reports no Vulkan support!", __FUNCTION__, __LINE__);
        return false;
    }

    fNeedPresentSurface = needPresentSurface;

    if (!this->createWindow(width, height, visible)) {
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
    return true;
}

void VulkanPlatform::destroy() {
    if (fDevice != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(fDevice);
    }
    this->destroySwapchain();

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

bool VulkanPlatform::createWindow(int width, int height, bool visible) {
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
    return true;
}

bool VulkanPlatform::createInstance() {
    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "Skia GL Backend";
    appInfo.applicationVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.pEngineName = "none";
    appInfo.engineVersion = VK_MAKE_VERSION(1, 0, 0);
    appInfo.apiVersion = fMaxAPIVersion;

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

    fInstanceExtensions.assign(extensions, extensions + extensionCount);

    VkResult result = vkCreateInstance(&createInfo, nullptr, &fInstance);
    if (result != VK_SUCCESS) {
        spdlog::error("[{}:{}] vkCreateInstance failed, result={}", __FUNCTION__, __LINE__,
                      static_cast<int>(result));
        return false;
    }
    return true;
}

bool VulkanPlatform::createSurface() {
    VkResult result = glfwCreateWindowSurface(fInstance, fWindow, nullptr, &fSurface);
    if (result != VK_SUCCESS) {
        spdlog::error("[{}:{}] glfwCreateWindowSurface failed, result={}", __FUNCTION__, __LINE__,
                      static_cast<int>(result));
        return false;
    }
    return true;
}

bool VulkanPlatform::pickPhysicalDevice() {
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
            fQueueFamilyIndex = graphicsIndex;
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
    fQueueFamilyIndex = fallbackQueueIndex;
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(fPhysicalDevice, &props);
    spdlog::info("[{}:{}] use Vulkan device: {}", __FUNCTION__, __LINE__, props.deviceName);
    return true;
}

bool VulkanPlatform::createDevice() {
    uint32_t extensionCount = 0;
    vkEnumerateDeviceExtensionProperties(fPhysicalDevice, nullptr, &extensionCount, nullptr);
    std::vector<VkExtensionProperties> available(extensionCount);
    vkEnumerateDeviceExtensionProperties(fPhysicalDevice, nullptr, &extensionCount,
                                         available.data());

    bool hasSwapchain = false;
    bool hasDriverProperties = false;
    for (const auto& ext : available) {
        if (std::strcmp(ext.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0) {
            hasSwapchain = true;
        }
        if (std::strcmp(ext.extensionName, VK_KHR_DRIVER_PROPERTIES_EXTENSION_NAME) == 0) {
            hasDriverProperties = true;
        }
    }
    if (fNeedPresentSurface && !hasSwapchain) {
        spdlog::error("[{}:{}] device does not support {}!", __FUNCTION__, __LINE__,
                      VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        return false;
    }

    std::vector<const char*> enabledExtensions;
    if (hasSwapchain) {
        enabledExtensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    }
    if (hasDriverProperties) {
        // Skia 需要它来正确应用驱动 workaround
        enabledExtensions.push_back(VK_KHR_DRIVER_PROPERTIES_EXTENSION_NAME);
    }
    fDeviceExtensions = enabledExtensions;

    float priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo{};
    queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queueInfo.queueFamilyIndex = fQueueFamilyIndex;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;

    VkPhysicalDeviceFeatures features{};

    VkDeviceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    createInfo.queueCreateInfoCount = 1;
    createInfo.pQueueCreateInfos = &queueInfo;
    createInfo.pEnabledFeatures = &features;
    createInfo.enabledExtensionCount = static_cast<uint32_t>(enabledExtensions.size());
    createInfo.ppEnabledExtensionNames = enabledExtensions.empty() ? nullptr
                                                                  : enabledExtensions.data();

    VkResult result = vkCreateDevice(fPhysicalDevice, &createInfo, nullptr, &fDevice);
    if (result != VK_SUCCESS) {
        spdlog::error("[{}:{}] vkCreateDevice failed, result={}", __FUNCTION__, __LINE__,
                      static_cast<int>(result));
        return false;
    }

    vkGetDeviceQueue(fDevice, fQueueFamilyIndex, 0, &fQueue);
    if (fQueue == VK_NULL_HANDLE) {
        spdlog::error("[{}:{}] can not get Vulkan graphics queue!", __FUNCTION__, __LINE__);
        return false;
    }
    return true;
}

PFN_vkVoidFunction VulkanPlatform::GetProc(const char* name, VkInstance instance, VkDevice device) {
    if (device != VK_NULL_HANDLE) {
        return vkGetDeviceProcAddr(device, name);
    }
    return vkGetInstanceProcAddr(instance, name);
}

bool VulkanPlatform::createSwapchain(int width, int height) {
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
    // Graphite 要求颜色渲染纹理同时具备 INPUT_ATTACHMENT usage
    if (caps.supportedUsageFlags & VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT) {
        usageFlags |= VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
    }
    if (caps.supportedUsageFlags & VK_IMAGE_USAGE_SAMPLED_BIT) {
        usageFlags |= VK_IMAGE_USAGE_SAMPLED_BIT;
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

    // 优先 UNORM，保持与离屏/GL 路径一致；没有 UNORM 时退回 sRGB。
    const VkFormat candidates[] = {
        VK_FORMAT_B8G8R8A8_UNORM,
        VK_FORMAT_R8G8B8A8_UNORM,
        VK_FORMAT_B8G8R8A8_SRGB,
        VK_FORMAT_R8G8B8A8_SRGB,
    };

    VkFormat chosen = VK_FORMAT_UNDEFINED;
    for (VkFormat candidate : candidates) {
        for (const auto& surfaceFormat : formats) {
            if (surfaceFormat.format == candidate) {
                chosen = candidate;
                break;
            }
        }
        if (chosen != VK_FORMAT_UNDEFINED) {
            break;
        }
    }
    if (chosen == VK_FORMAT_UNDEFINED) {
        spdlog::error("[{}:{}] no supported swapchain format found!", __FUNCTION__, __LINE__);
        return false;
    }

    VkSwapchainCreateInfoKHR createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    createInfo.surface = fSurface;
    createInfo.minImageCount = imageCount;
    createInfo.imageFormat = chosen;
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
    fImages.resize(fImageCount);
    vkGetSwapchainImagesKHR(fDevice, fSwapchain, &fImageCount, fImages.data());

    fFormat = chosen;
    fExtent = extent;
    fUsageFlags = usageFlags;
    fSwapchainOutOfDate = false;
    ++fSwapchainGeneration;

    spdlog::info("[{}:{}] swapchain: {}x{}, format={}, images={}", __FUNCTION__, __LINE__,
                 extent.width, extent.height, static_cast<int>(chosen), fImageCount);
    return true;
}

void VulkanPlatform::destroySwapchain() {
    if (fSwapchain != VK_NULL_HANDLE && fDevice != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(fDevice, fSwapchain, nullptr);
    }
    fSwapchain = VK_NULL_HANDLE;
    fImages.clear();
    fImageCount = 0;
    fFormat = VK_FORMAT_UNDEFINED;
    fExtent = {0, 0};
    fUsageFlags = 0;
}

bool VulkanPlatform::recreateSwapchain() {
    if (fDevice == VK_NULL_HANDLE || fSurface == VK_NULL_HANDLE) {
        return false;
    }
    vkDeviceWaitIdle(fDevice);

    // 先让后端释放包着旧 VkImage 的 SkSurface
    if (fSwapchainResetCallback) {
        fSwapchainResetCallback();
    }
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

bool VulkanPlatform::swapchainNeedsRecreate() const {
    if (fSwapchain == VK_NULL_HANDLE || fSwapchainOutOfDate) {
        return true;
    }
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(fWindow, &width, &height);
    return static_cast<uint32_t>(width) != fExtent.width ||
           static_cast<uint32_t>(height) != fExtent.height;
}

VulkanPlatform::AcquireResult VulkanPlatform::acquireFrame(AcquiredFrame* frame) {
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (this->swapchainNeedsRecreate()) {
            if (!this->recreateSwapchain()) {
                return AcquireResult::kError;
            }
        }

        VkSemaphore semaphore = VK_NULL_HANDLE;
        if (!this->createSemaphore(&semaphore)) {
            return AcquireResult::kError;
        }

        uint32_t imageIndex = 0;
        VkResult result = vkAcquireNextImageKHR(fDevice, fSwapchain, UINT64_MAX, semaphore,
                                                VK_NULL_HANDLE, &imageIndex);
        if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
            this->destroySemaphore(semaphore);
            fSwapchainOutOfDate = true;
            continue;
        }
        if (result != VK_SUCCESS) {
            this->destroySemaphore(semaphore);
            spdlog::error("[{}:{}] vkAcquireNextImageKHR failed, result={}", __FUNCTION__,
                          __LINE__, static_cast<int>(result));
            return AcquireResult::kError;
        }
        if (imageIndex >= fImageCount) {
            this->destroySemaphore(semaphore);
            spdlog::error("[{}:{}] acquired image index {} out of range!", __FUNCTION__, __LINE__,
                          imageIndex);
            return AcquireResult::kError;
        }

        frame->imageIndex = imageIndex;
        frame->acquireSemaphore = semaphore;
        return AcquireResult::kOk;
    }
    return AcquireResult::kOutOfDate;
}

bool VulkanPlatform::presentFrame(const AcquiredFrame& frame, VkSemaphore renderFinished) {
    if (fSwapchain == VK_NULL_HANDLE || fQueue == VK_NULL_HANDLE) {
        return false;
    }

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &fSwapchain;
    uint32_t imageIndex = frame.imageIndex;
    presentInfo.pImageIndices = &imageIndex;
    if (renderFinished != VK_NULL_HANDLE) {
        presentInfo.waitSemaphoreCount = 1;
        presentInfo.pWaitSemaphores = &renderFinished;
    }

    VkResult result = vkQueuePresentKHR(fQueue, &presentInfo);
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
        fSwapchainOutOfDate = true;
        return true;
    }
    if (result != VK_SUCCESS) {
        spdlog::error("[{}:{}] vkQueuePresentKHR failed, result={}", __FUNCTION__, __LINE__,
                      static_cast<int>(result));
        return false;
    }
    return true;
}

bool VulkanPlatform::createSemaphore(VkSemaphore* semaphore) const {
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

void VulkanPlatform::destroySemaphore(VkSemaphore semaphore) const {
    if (semaphore != VK_NULL_HANDLE && fDevice != VK_NULL_HANDLE) {
        vkDestroySemaphore(fDevice, semaphore, nullptr);
    }
}

void VulkanPlatform::waitIdle() const {
    if (fDevice != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(fDevice);
    }
}

bool VulkanPlatform::formatIsSrgb() const {
    return fFormat == VK_FORMAT_B8G8R8A8_SRGB || fFormat == VK_FORMAT_R8G8B8A8_SRGB;
}
