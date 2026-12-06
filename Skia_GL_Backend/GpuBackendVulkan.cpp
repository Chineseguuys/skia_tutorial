#include "GaneshBackendBase.h"
#include "VulkanPlatform.h"

#include <vulkan/vulkan.h>

#include <spdlog/spdlog.h>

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
#include "skia/include/gpu/vk/VulkanExtensions.h"
#include "skia/include/gpu/vk/VulkanMutableTextureState.h"

#include "src/gpu/GpuTypesPriv.h"
#include "src/gpu/vk/vulkanmemoryallocator/VulkanMemoryAllocatorPriv.h"

namespace {

class GaneshVulkanBackend final : public GaneshBackendBase {
public:
    ~GaneshVulkanBackend() override { this->destroy(); }

    bool initialize(int width, int height, bool visible, bool needPresentSurface) override;
    SkSurface* beginFrame() override;
    void present() override;
    void destroy() override;
    const char* name() const override { return "Ganesh vulkan"; }

private:
    bool rebuildSwapchainSurfaces();
    void resetSwapchainSurfaces();

    VulkanPlatform fPlatform;
    skgpu::VulkanExtensions fExtensions;
    std::vector<sk_sp<SkSurface>> fSurfaces;
    std::vector<VkSemaphore> fRenderSemaphores;
    uint64_t fSurfacesGeneration = 0;
    VulkanPlatform::AcquiredFrame fCurrentFrame;
    SkSurface* fCurrentSurface = nullptr;
    bool fFrameReady = false;
};

bool GaneshVulkanBackend::initialize(int width, int height, bool visible,
                                     bool needPresentSurface) {
    if (!fPlatform.initialize(width, height, visible, needPresentSurface)) {
        return false;
    }
    fWindow = fPlatform.window();
    fPlatform.setSwapchainResetCallback([this]() { this->resetSwapchainSurfaces(); });

    skgpu::VulkanBackendContext backendContext;
    backendContext.fInstance = fPlatform.instance();
    backendContext.fPhysicalDevice = fPlatform.physicalDevice();
    backendContext.fDevice = fPlatform.device();
    backendContext.fQueue = fPlatform.queue();
    backendContext.fGraphicsQueueIndex = fPlatform.queueFamilyIndex();
    backendContext.fMaxAPIVersion = fPlatform.maxApiVersion();
    backendContext.fGetProc = &VulkanPlatform::GetProc;
    fExtensions.init(&VulkanPlatform::GetProc,
                     fPlatform.instance(),
                     fPlatform.physicalDevice(),
                     static_cast<uint32_t>(fPlatform.instanceExtensions().size()),
                     fPlatform.instanceExtensions().data(),
                     static_cast<uint32_t>(fPlatform.deviceExtensions().size()),
                     fPlatform.deviceExtensions().data());
    backendContext.fVkExtensions = &fExtensions;
    // 最新 Skia 移除了内部 VMA 兜底，必须显式提供内存分配器
    backendContext.fMemoryAllocator = skgpu::VulkanMemoryAllocators::Make(
        backendContext, skgpu::ThreadSafe::kNo);
    if (!backendContext.fMemoryAllocator) {
        spdlog::error("[{}:{}] can not create Vulkan memory allocator!", __FUNCTION__, __LINE__);
        return false;
    }

    fContext = GrDirectContexts::MakeVulkan(backendContext);
    if (!fContext) {
        spdlog::error("[{}:{}] can not create Vulkan GrDirectContext!", __FUNCTION__, __LINE__);
        return false;
    }

    if (needPresentSurface) {
        if (!fPlatform.createSwapchain(width, height)) {
            return false;
        }
        if (!this->rebuildSwapchainSurfaces()) {
            return false;
        }
    }
    return true;
}

void GaneshVulkanBackend::resetSwapchainSurfaces() {
    fCurrentSurface = nullptr;
    fFrameReady = false;
    fSurfaces.clear();
    for (VkSemaphore semaphore : fRenderSemaphores) {
        fPlatform.destroySemaphore(semaphore);
    }
    fRenderSemaphores.clear();
    fSurfacesGeneration = 0;
}

bool GaneshVulkanBackend::rebuildSwapchainSurfaces() {
    if (!fContext || !fPlatform.hasPresentSurface()) {
        return false;
    }
    if (!fSurfaces.empty() && fSurfacesGeneration == fPlatform.swapchainGeneration()) {
        return true;
    }

    this->resetSwapchainSurfaces();

    const uint32_t imageCount = fPlatform.imageCount();
    if (imageCount == 0) {
        return false;
    }
    const VkExtent2D extent = fPlatform.extent();
    const bool bgra = fPlatform.format() == VK_FORMAT_B8G8R8A8_UNORM ||
                      fPlatform.format() == VK_FORMAT_B8G8R8A8_SRGB;
    sk_sp<SkColorSpace> colorSpace = fPlatform.formatIsSrgb() ? SkColorSpace::MakeSRGB() : nullptr;
    SkSurfaceProps surfaceProps;

    fSurfaces.reserve(imageCount);
    for (uint32_t i = 0; i < imageCount; ++i) {
        GrVkImageInfo imageInfo;
        imageInfo.fImage = fPlatform.image(i);
        imageInfo.fAlloc = skgpu::VulkanAlloc();
        imageInfo.fImageTiling = VK_IMAGE_TILING_OPTIMAL;
        imageInfo.fImageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        imageInfo.fFormat = fPlatform.format();
        imageInfo.fImageUsageFlags = fPlatform.usageFlags();
        imageInfo.fSampleCount = 1;
        imageInfo.fLevelCount = 1;
        imageInfo.fCurrentQueueFamily = fPlatform.queueFamilyIndex();
        imageInfo.fProtected = skgpu::Protected::kNo;
        imageInfo.fSharingMode = VK_SHARING_MODE_EXCLUSIVE;

        GrBackendRenderTarget renderTarget =
            GrBackendRenderTargets::MakeVk(extent.width, extent.height, imageInfo);
        sk_sp<SkSurface> surface = SkSurfaces::WrapBackendRenderTarget(
            fContext.get(),
            renderTarget,
            kTopLeft_GrSurfaceOrigin,
            bgra ? kBGRA_8888_SkColorType : kRGBA_8888_SkColorType,
            colorSpace,
            &surfaceProps);
        if (!surface) {
            spdlog::error("[{}:{}] can not wrap swapchain image {} as SkSurface!", __FUNCTION__,
                          __LINE__, i);
            this->resetSwapchainSurfaces();
            return false;
        }
        fSurfaces.push_back(std::move(surface));
    }

    fRenderSemaphores.resize(imageCount, VK_NULL_HANDLE);
    for (auto& semaphore : fRenderSemaphores) {
        if (!fPlatform.createSemaphore(&semaphore)) {
            this->resetSwapchainSurfaces();
            return false;
        }
    }

    fSurfacesGeneration = fPlatform.swapchainGeneration();
    spdlog::info("[{}:{}] wrap {} swapchain images", __FUNCTION__, __LINE__, imageCount);
    return true;
}

SkSurface* GaneshVulkanBackend::beginFrame() {
    if (!fPlatform.hasPresentSurface()) {
        return nullptr;
    }

    VulkanPlatform::AcquireResult result = fPlatform.acquireFrame(&fCurrentFrame);
    if (result != VulkanPlatform::AcquireResult::kOk) {
        return nullptr;
    }

    if (fSurfaces.empty() || fSurfacesGeneration != fPlatform.swapchainGeneration()) {
        if (!this->rebuildSwapchainSurfaces()) {
            fPlatform.destroySemaphore(fCurrentFrame.acquireSemaphore);
            return nullptr;
        }
    }
    if (fCurrentFrame.imageIndex >= fSurfaces.size()) {
        spdlog::error("[{}:{}] acquired image index {} out of range!", __FUNCTION__, __LINE__,
                      fCurrentFrame.imageIndex);
        fPlatform.destroySemaphore(fCurrentFrame.acquireSemaphore);
        return nullptr;
    }

    SkSurface* surface = fSurfaces[fCurrentFrame.imageIndex].get();
    GrBackendSemaphore waitSemaphore = GrBackendSemaphores::MakeVk(fCurrentFrame.acquireSemaphore);
    if (!surface->wait(1, &waitSemaphore)) {
        // Skia 不会等待时信号量仍归调用方所有，必须自己销毁
        fPlatform.destroySemaphore(fCurrentFrame.acquireSemaphore);
        spdlog::warn("[{}:{}] Skia refused to wait on the acquire semaphore, skip frame",
                     __FUNCTION__, __LINE__);
        return nullptr;
    }

    fCurrentSurface = surface;
    fFrameReady = true;
    return surface;
}

void GaneshVulkanBackend::present() {
    if (!fFrameReady || !fCurrentSurface || !fContext) {
        return;
    }
    fFrameReady = false;

    VkSemaphore renderSemaphore = fRenderSemaphores[fCurrentFrame.imageIndex];
    GrBackendSemaphore signalSemaphore = GrBackendSemaphores::MakeVk(renderSemaphore);
    GrFlushInfo flushInfo;
    flushInfo.fNumSemaphores = 1;
    flushInfo.fSignalSemaphores = &signalSemaphore;

    skgpu::MutableTextureState presentState = skgpu::MutableTextureStates::MakeVulkan(
        VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, fPlatform.queueFamilyIndex());
    GrSemaphoresSubmitted submitted = fContext->flush(fCurrentSurface, flushInfo, &presentState);
    fContext->submit();

    if (submitted == GrSemaphoresSubmitted::kYes) {
        fPlatform.presentFrame(fCurrentFrame, renderSemaphore);
    } else {
        // 没有提交信号量时不能等待它，否则会永久阻塞
        vkQueueWaitIdle(fPlatform.queue());
        fPlatform.presentFrame(fCurrentFrame, VK_NULL_HANDLE);
    }

    fCurrentSurface = nullptr;
}

void GaneshVulkanBackend::destroy() {
    fFrameReady = false;
    fPlatform.waitIdle();
    this->resetSwapchainSurfaces();
    this->releaseOffscreenTarget();
    fContext.reset();
    fPlatform.destroy();
    fWindow = nullptr;
}

}  // namespace

std::unique_ptr<GpuBackend> createVulkanBackend() {
    return std::make_unique<GaneshVulkanBackend>();
}
