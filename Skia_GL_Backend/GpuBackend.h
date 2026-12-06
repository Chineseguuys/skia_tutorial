#ifndef GPU_BACKEND_H
#define GPU_BACKEND_H

#include <memory>

#include "skia/include/core/SkImageInfo.h"
#include "skia/include/core/SkRefCnt.h"
#include "skia/include/core/SkSurface.h"

struct GLFWwindow;
struct DrawOptions;
class SkBitmap;

enum class GpuBackendType {
    kGL,
    kVulkan,
    kGraphiteVulkan,
};

// GPU 后端抽象：只负责创建上下文、提供离屏/窗口绘制目标、提交与呈现，以及销毁。
// 绘制逻辑仍然只依赖 SkCanvas / SkSurface，不感知具体后端。
class GpuBackend {
public:
    virtual ~GpuBackend() = default;

    // 创建 GLFW 窗口与 GPU 上下文。
    // visible:            窗口是否可见
    // needPresentSurface: 是否需要可呈现的窗口 surface
    virtual bool initialize(int width, int height, bool visible, bool needPresentSurface) = 0;

    GLFWwindow* window() const { return fWindow; }

    // 给 examples 准备 backend 纹理/渲染目标（仅 GL 实现，其它后端为空操作）
    virtual bool setupExampleResources(const SkBitmap& source, const DrawOptions& options) = 0;

    // 显示路径是否需要离屏中转：Ganesh 需要，Graphite 直接画到窗口
    virtual bool needsOffscreenTarget() const = 0;

    // 离屏目标：-S 出图用；Ganesh 显示路径也用它做中转
    virtual bool createOffscreenTarget(int width, int height) = 0;
    virtual SkSurface* offscreenTarget() = 0;

    // 每帧：获取呈现目标（窗口 surface）
    virtual SkSurface* beginFrame() = 0;
    // 本帧 effect 应该画到哪个 surface
    virtual SkSurface* effectTarget(SkSurface* presentTarget) = 0;
    // 把 effect 结果合成到呈现目标（Ganesh 贴图，Graphite 空实现）
    virtual void composite(SkSurface* presentTarget) = 0;
    // 提交并呈现
    virtual void present() = 0;

    // 等待 GPU 完成（-S 用）
    virtual void sync() = 0;
    // 同步回读（-S 用；Graphite 暂不支持）
    virtual bool readPixels(SkSurface* surface, const SkImageInfo& info,
                            void* dst, size_t rowBytes) = 0;

    // 释放 GPU 资源并销毁窗口。必须在所有 SkSurface / SkImage 释放之后调用。
    virtual void destroy() = 0;

    virtual const char* name() const = 0;

protected:
    GLFWwindow* fWindow = nullptr;
};

std::unique_ptr<GpuBackend> createGLBackend();
std::unique_ptr<GpuBackend> createVulkanBackend();
std::unique_ptr<GpuBackend> createGraphiteVulkanBackend();
std::unique_ptr<GpuBackend> createGpuBackend(GpuBackendType type);

#endif  // GPU_BACKEND_H
