#ifndef GPU_BACKEND_H
#define GPU_BACKEND_H

#include <memory>

#include "skia/include/core/SkRefCnt.h"
#include "skia/include/core/SkSurface.h"

struct GLFWwindow;
struct DrawOptions;
class GrDirectContext;
class SkBitmap;

enum class GpuBackendType {
    kGL,
    kVulkan,
};

// GPU 后端抽象：只负责创建上下文、提供窗口呈现目标、提交呈现以及销毁。
// 绘制逻辑仍然只依赖 SkCanvas / SkSurface，不感知具体后端。
class GpuBackend {
public:
    virtual ~GpuBackend() = default;

    // 创建 GLFW 窗口与 GPU 上下文。
    // visible:            窗口是否可见
    // needPresentSurface: 是否需要可呈现的窗口 surface（Vulkan 阶段 1 尚不支持）
    // 返回 false 表示初始化失败，调用方应退出。
    virtual bool initialize(int width, int height, bool visible, bool needPresentSurface) = 0;

    GLFWwindow* window() const { return fWindow; }

    virtual GrDirectContext* grContext() const = 0;

    // 给 examples 准备 backend 纹理/渲染目标（GL 用裸 GL 实现，Vulkan 阶段 1 为空实现）
    virtual bool setupExampleResources(const SkBitmap& source, const DrawOptions& options) = 0;

    // 每帧：返回本帧的呈现目标；没有窗口呈现目标时返回 nullptr。
    virtual SkSurface* beginFrame() = 0;

    // 每帧：提交绘制并呈现到窗口。
    virtual void present() = 0;

    // 释放 GPU 资源并销毁窗口。必须在所有 SkSurface / SkImage 释放之后调用。
    virtual void destroy() = 0;

    virtual const char* name() const = 0;

protected:
    GLFWwindow* fWindow = nullptr;
    sk_sp<SkSurface> fWindowSurface;
};

std::unique_ptr<GpuBackend> createGLBackend();
std::unique_ptr<GpuBackend> createVulkanBackend();
std::unique_ptr<GpuBackend> createGpuBackend(GpuBackendType type);

#endif // GPU_BACKEND_H
