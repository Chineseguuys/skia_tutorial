#include "GpuBackend.h"
#include "VulkanPlatform.h"

#include <vulkan/vulkan.h>

#include <spdlog/spdlog.h>

#include <memory>
#include <utility>
#include <vector>

#include "skia/include/core/SkColorSpace.h"
#include "skia/include/core/SkSurfaceProps.h"
#include "skia/include/gpu/graphite/BackendSemaphore.h"
#include "skia/include/gpu/graphite/Context.h"
#include "skia/include/gpu/graphite/ContextOptions.h"
#include "skia/include/gpu/graphite/Image.h"
#include "skia/include/gpu/graphite/Recorder.h"
#include "skia/include/gpu/graphite/Surface.h"
#include "skia/include/gpu/graphite/vk/VulkanGraphiteContext.h"
#include "skia/include/gpu/graphite/vk/VulkanGraphiteTypes.h"
#include "skia/include/gpu/vk/VulkanBackendContext.h"
#include "skia/include/gpu/vk/VulkanExtensions.h"
#include "skia/include/gpu/vk/VulkanMutableTextureState.h"

#include "Effect.h"

#include "src/gpu/GpuTypesPriv.h"
#include "src/gpu/vk/vulkanmemoryallocator/VulkanMemoryAllocatorPriv.h"

namespace {

class GraphiteVulkanBackend final : public GpuBackend {
public:
    ~GraphiteVulkanBackend() override { this->destroy(); }

    bool initialize(int width, int height, bool visible, bool needPresentSurface) override;
    bool setupExampleResources(const SkBitmap& source, const DrawOptions& options) override;
    bool needsOffscreenTarget() const override { return false; }

    bool createOffscreenTarget(int width, int height) override {
        spdlog::error("[{}:{}] Graphite backend does not support offscreen (-S) output yet",
                      __FUNCTION__, __LINE__);
        return false;
    }
    SkSurface* offscreenTarget() override { return nullptr; }

    SkSurface* beginFrame() override;
    SkSurface* effectTarget(SkSurface* presentTarget) override { return presentTarget; }
    void composite(SkSurface*) override {}
    void present() override;

    void sync() override;
    bool readPixels(SkSurface*, const SkImageInfo&, void*, size_t) override { return false; }

    void destroy() override;
    const char* name() const override { return "Graphite vulkan"; }

private:
    bool rebuildSwapchainImages();
    void resetSwapchainImages();

    struct SwapchainImage {
        sk_sp<SkSurface> fSurface;
        VkSemaphore fRenderCompletionSemaphore = VK_NULL_HANDLE;
    };

    VulkanPlatform fPlatform;
    skgpu::VulkanExtensions fExtensions;
    std::unique_ptr<skgpu::graphite::Context> fContext;
    std::unique_ptr<skgpu::graphite::Recorder> fRecorder;

    std::vector<SwapchainImage> fImages;
    uint64_t fImagesGeneration = 0;
    VulkanPlatform::AcquiredFrame fCurrentFrame;
    SkSurface* fCurrentSurface = nullptr;
};

bool GraphiteVulkanBackend::initialize(int width, int height, bool visible,
                                       bool needPresentSurface) {
    if (!fPlatform.initialize(width, height, visible, needPresentSurface)) {
        return false;
    }
    fWindow = fPlatform.window();
    fPlatform.setSwapchainResetCallback([this]() { this->resetSwapchainImages(); });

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

    skgpu::graphite::ContextOptions contextOptions;
    fContext = skgpu::graphite::ContextFactory::MakeVulkan(backendContext, contextOptions);
    if (!fContext) {
        spdlog::error("[{}:{}] can not create Graphite Vulkan Context!", __FUNCTION__, __LINE__);
        return false;
    }

    fRecorder = fContext->makeRecorder();
    if (!fRecorder) {
        spdlog::error("[{}:{}] can not create Graphite Recorder!", __FUNCTION__, __LINE__);
        return false;
    }

    if (needPresentSurface) {
        if (!fPlatform.createSwapchain(width, height)) {
            return false;
        }
        if (!this->rebuildSwapchainImages()) {
            return false;
        }
    }
    return true;
}

bool GraphiteVulkanBackend::setupExampleResources(const SkBitmap& source, const DrawOptions&) {
    if (!fRecorder) {
        return false;
    }
    if (source.empty() || !image) {
        return true;
    }
    // Graphite 不会自动把 raster image 上传成纹理，这里显式转换一次
    sk_sp<SkImage> texture = SkImages::TextureFromImage(fRecorder.get(), image.get());
    if (!texture) {
        spdlog::error("[{}:{}] can not upload image to Graphite texture!", __FUNCTION__, __LINE__);
        return false;
    }
    image = std::move(texture);
    return true;
}

void GraphiteVulkanBackend::resetSwapchainImages() {    fCurrentSurface = nullptr;
    for (auto& image : fImages) {
        fPlatform.destroySemaphore(image.fRenderCompletionSemaphore);
    }
    fImages.clear();
    fImagesGeneration = 0;
}

bool GraphiteVulkanBackend::rebuildSwapchainImages() {
    if (!fContext || !fRecorder || !fPlatform.hasPresentSurface()) {
        return false;
    }
    if (!fImages.empty() && fImagesGeneration == fPlatform.swapchainGeneration()) {
        return true;
    }

    this->resetSwapchainImages();

    const uint32_t imageCount = fPlatform.imageCount();
    if (imageCount == 0) {
        return false;
    }
    const VkExtent2D extent = fPlatform.extent();
    const SkISize dimensions = SkISize::Make(static_cast<int>(extent.width),
                                             static_cast<int>(extent.height));
    sk_sp<SkColorSpace> colorSpace = fPlatform.formatIsSrgb() ? SkColorSpace::MakeSRGB() : nullptr;
    SkSurfaceProps surfaceProps;

    fImages.resize(imageCount);
    for (uint32_t i = 0; i < imageCount; ++i) {
        skgpu::graphite::VulkanTextureInfo textureInfo;
        textureInfo.fImageTiling = VK_IMAGE_TILING_OPTIMAL;
        textureInfo.fFormat = fPlatform.format();
        textureInfo.fImageUsageFlags = fPlatform.usageFlags();
        textureInfo.fSharingMode = VK_SHARING_MODE_EXCLUSIVE;

        skgpu::graphite::BackendTexture backendTexture =
            skgpu::graphite::BackendTextures::MakeVulkan(dimensions,
                                                         textureInfo,
                                                         VK_IMAGE_LAYOUT_UNDEFINED,
                                                         fPlatform.queueFamilyIndex(),
                                                         fPlatform.image(i),
                                                         skgpu::VulkanAlloc());
        if (!backendTexture.isValid()) {
            spdlog::error("[{}:{}] can not wrap swapchain image {}!", __FUNCTION__, __LINE__, i);
            this->resetSwapchainImages();
            return false;
        }

        fImages[i].fSurface = SkSurfaces::WrapBackendTexture(
            fRecorder.get(), backendTexture, colorSpace, &surfaceProps);
        if (!fImages[i].fSurface) {
            spdlog::error("[{}:{}] can not wrap swapchain image {} as SkSurface!", __FUNCTION__,
                          __LINE__, i);
            this->resetSwapchainImages();
            return false;
        }

        if (!fPlatform.createSemaphore(&fImages[i].fRenderCompletionSemaphore)) {
            this->resetSwapchainImages();
            return false;
        }
    }

    fImagesGeneration = fPlatform.swapchainGeneration();
    spdlog::info("[{}:{}] wrap {} swapchain images", __FUNCTION__, __LINE__, imageCount);
    return true;
}

SkSurface* GraphiteVulkanBackend::beginFrame() {
    if (!fPlatform.hasPresentSurface()) {
        return nullptr;
    }

    VulkanPlatform::AcquireResult result = fPlatform.acquireFrame(&fCurrentFrame);
    if (result != VulkanPlatform::AcquireResult::kOk) {
        return nullptr;
    }

    if (fImages.empty() || fImagesGeneration != fPlatform.swapchainGeneration()) {
        if (!this->rebuildSwapchainImages()) {
            fPlatform.destroySemaphore(fCurrentFrame.acquireSemaphore);
            return nullptr;
        }
    }
    if (fCurrentFrame.imageIndex >= fImages.size()) {
        spdlog::error("[{}:{}] acquired image index {} out of range!", __FUNCTION__, __LINE__,
                      fCurrentFrame.imageIndex);
        fPlatform.destroySemaphore(fCurrentFrame.acquireSemaphore);
        return nullptr;
    }

    fCurrentSurface = fImages[fCurrentFrame.imageIndex].fSurface.get();
    return fCurrentSurface;
}

void GraphiteVulkanBackend::present() {
    if (!fCurrentSurface || !fContext || !fRecorder) {
        return;
    }

    std::unique_ptr<skgpu::graphite::Recording> recording = fRecorder->snap();
    if (!recording) {
        // 没有待提交的绘制，acquire 信号量仍归我们持有
        fPlatform.destroySemaphore(fCurrentFrame.acquireSemaphore);
        fCurrentFrame.acquireSemaphore = VK_NULL_HANDLE;
        fCurrentSurface = nullptr;
        return;
    }

    const VkSemaphore renderSemaphore =
        fImages[fCurrentFrame.imageIndex].fRenderCompletionSemaphore;

    skgpu::graphite::InsertRecordingInfo info;
    info.fRecording = recording.get();
    info.fTargetSurface = fCurrentSurface;

    skgpu::MutableTextureState presentState = skgpu::MutableTextureStates::MakeVulkan(
        VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, fPlatform.queueFamilyIndex());
    info.fTargetTextureState = &presentState;

    skgpu::graphite::BackendSemaphore acquireSemaphore =
        skgpu::graphite::BackendSemaphores::MakeVulkan(fCurrentFrame.acquireSemaphore);
    info.fNumWaitSemaphores = 1;
    info.fWaitSemaphores = &acquireSemaphore;

    skgpu::graphite::BackendSemaphore signalSemaphore =
        skgpu::graphite::BackendSemaphores::MakeVulkan(renderSemaphore);
    info.fNumSignalSemaphores = 1;
    info.fSignalSemaphores = &signalSemaphore;

    // acquire 信号量的所有权交给 Graphite，提交完成后由 finishedProc 销毁
    struct FinishContext {
        VkDevice fDevice;
        VkSemaphore fSemaphore;
    };
    auto* finishContext = new FinishContext{fPlatform.device(), fCurrentFrame.acquireSemaphore};
    info.fFinishedContext = finishContext;
    info.fFinishedProc = [](skgpu::graphite::GpuFinishedContext context,
                            skgpu::CallbackResult status) {
        auto* finish = reinterpret_cast<FinishContext*>(context);
        if (status != skgpu::CallbackResult::kSuccess) {
            spdlog::warn("[GraphiteVulkanBackend] recording insertion failed");
        }
        vkDestroySemaphore(finish->fDevice, finish->fSemaphore, nullptr);
        delete finish;
    };

    skgpu::graphite::InsertStatus insertStatus = fContext->insertRecording(info);
    if (insertStatus != skgpu::graphite::InsertStatus::kSuccess) {
        spdlog::error("[{}:{}] insertRecording failed: {}", __FUNCTION__, __LINE__,
                      insertStatus.message());
        // finishedProc 不会接管时自己销毁，避免泄漏
        fPlatform.destroySemaphore(fCurrentFrame.acquireSemaphore);
        fCurrentFrame.acquireSemaphore = VK_NULL_HANDLE;
        fCurrentSurface = nullptr;
        return;
    }

    fContext->submit(skgpu::graphite::SyncToCpu::kNo);
    // finishedProc 会销毁 acquire 信号量，这里清空避免误用
    fCurrentFrame.acquireSemaphore = VK_NULL_HANDLE;

    fPlatform.presentFrame(fCurrentFrame, renderSemaphore);
    fCurrentSurface = nullptr;
}

void GraphiteVulkanBackend::sync() {
    if (fContext) {
        fContext->submit(skgpu::graphite::SyncToCpu::kYes);
    }
}

void GraphiteVulkanBackend::destroy() {
    // 先等 GPU 空闲，再按 image -> recorder -> context -> 平台 的顺序释放
    fPlatform.waitIdle();
    this->resetSwapchainImages();
    fRecorder.reset();
    fContext.reset();
    fPlatform.destroy();
    fWindow = nullptr;
}

}  // namespace

std::unique_ptr<GpuBackend> createGraphiteVulkanBackend() {
    return std::make_unique<GraphiteVulkanBackend>();
}
