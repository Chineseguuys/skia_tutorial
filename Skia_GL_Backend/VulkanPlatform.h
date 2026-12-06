#ifndef VULKAN_PLATFORM_H
#define VULKAN_PLATFORM_H

#include <vulkan/vulkan.h>

#include <cstdint>
#include <functional>
#include <vector>

struct GLFWwindow;

// Vulkan 平台层：窗口、instance、device、surface、swapchain 以及每帧的 acquire/present。
// 不包含任何 Skia 类型，swapchain image 的包装交给具体后端（Ganesh / Graphite）。
class VulkanPlatform {
public:
    struct AcquiredFrame {
        uint32_t imageIndex = 0;
        VkSemaphore acquireSemaphore = VK_NULL_HANDLE;
    };

    enum class AcquireResult {
        kOk,
        kOutOfDate,
        kError,
    };

    VulkanPlatform() = default;
    ~VulkanPlatform();

    // 创建窗口（GLFW_NO_API）+ instance/device/surface；needPresentSurface 时还需要 VK_KHR_surface。
    bool initialize(int width, int height, bool visible, bool needPresentSurface);
    // 销毁 swapchain/device/surface/instance/窗口。调用前后端应先释放自己的 Skia 对象。
    void destroy();

    GLFWwindow* window() const { return fWindow; }
    VkInstance instance() const { return fInstance; }
    VkPhysicalDevice physicalDevice() const { return fPhysicalDevice; }
    VkDevice device() const { return fDevice; }
    VkQueue queue() const { return fQueue; }
    uint32_t queueFamilyIndex() const { return fQueueFamilyIndex; }
    uint32_t maxApiVersion() const { return fMaxAPIVersion; }
    VkSurfaceKHR surface() const { return fSurface; }
    bool hasPresentSurface() const { return fSurface != VK_NULL_HANDLE; }

    // 已启用的实例/设备扩展，用于构造 skgpu::VulkanExtensions
    const std::vector<const char*>& instanceExtensions() const { return fInstanceExtensions; }
    const std::vector<const char*>& deviceExtensions() const { return fDeviceExtensions; }

    // 给 skgpu::VulkanBackendContext::fGetProc 用
    static PFN_vkVoidFunction GetProc(const char* name, VkInstance instance, VkDevice device);

    // swapchain
    bool createSwapchain(int width, int height);
    void destroySwapchain();
    bool recreateSwapchain();
    bool swapchainNeedsRecreate() const;
    uint64_t swapchainGeneration() const { return fSwapchainGeneration; }

    uint32_t imageCount() const { return fImageCount; }
    VkImage image(uint32_t index) const { return fImages[index]; }
    VkFormat format() const { return fFormat; }
    VkExtent2D extent() const { return fExtent; }
    VkImageUsageFlags usageFlags() const { return fUsageFlags; }
    bool formatIsSrgb() const;

    // swapchain 重建时会先回调，后端在这里释放包着旧 VkImage 的 SkSurface
    void setSwapchainResetCallback(std::function<void()> callback) {
        fSwapchainResetCallback = std::move(callback);
    }

    // 每帧：acquire；out-of-date 时自动重建 swapchain 并重试一次
    AcquireResult acquireFrame(AcquiredFrame* frame);
    bool presentFrame(const AcquiredFrame& frame, VkSemaphore renderFinished);

    bool createSemaphore(VkSemaphore* semaphore) const;
    void destroySemaphore(VkSemaphore semaphore) const;

    // 等待 GPU 空闲，销毁 Context/Recorder 之前调用
    void waitIdle() const;

private:
    bool createWindow(int width, int height, bool visible);
    bool createInstance();
    bool createSurface();
    bool pickPhysicalDevice();
    bool createDevice();

    GLFWwindow* fWindow = nullptr;
    bool fNeedPresentSurface = false;

    VkInstance fInstance = VK_NULL_HANDLE;
    VkPhysicalDevice fPhysicalDevice = VK_NULL_HANDLE;
    VkDevice fDevice = VK_NULL_HANDLE;
    VkQueue fQueue = VK_NULL_HANDLE;
    uint32_t fQueueFamilyIndex = 0;
    uint32_t fMaxAPIVersion = VK_API_VERSION_1_1;
    VkSurfaceKHR fSurface = VK_NULL_HANDLE;

    VkSwapchainKHR fSwapchain = VK_NULL_HANDLE;
    VkFormat fFormat = VK_FORMAT_UNDEFINED;
    VkExtent2D fExtent = {0, 0};
    VkImageUsageFlags fUsageFlags = 0;
    uint32_t fImageCount = 0;
    std::vector<VkImage> fImages;
    uint64_t fSwapchainGeneration = 0;
    bool fSwapchainOutOfDate = false;

    std::vector<const char*> fInstanceExtensions;
    std::vector<const char*> fDeviceExtensions;

    std::function<void()> fSwapchainResetCallback;
};

#endif  // VULKAN_PLATFORM_H
