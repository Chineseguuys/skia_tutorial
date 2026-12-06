#ifndef GANESH_BACKEND_BASE_H
#define GANESH_BACKEND_BASE_H

#include "GpuBackend.h"

#include "skia/include/gpu/ganesh/GrBackendSurface.h"

class GrDirectContext;

// Ganesh（GL / Vulkan）共用的离屏目标、合成、同步与回读实现。
class GaneshBackendBase : public GpuBackend {
public:
    bool setupExampleResources(const SkBitmap& source, const DrawOptions& options) override;
    bool needsOffscreenTarget() const override { return true; }

    bool createOffscreenTarget(int width, int height) override;
    SkSurface* offscreenTarget() override { return fOffscreenSurface.get(); }
    SkSurface* effectTarget(SkSurface* presentTarget) override { return fOffscreenSurface.get(); }
    void composite(SkSurface* presentTarget) override;

    void sync() override;
    bool readPixels(SkSurface* surface, const SkImageInfo& info,
                    void* dst, size_t rowBytes) override;

protected:
    // 必须在销毁 GrDirectContext 之前调用
    void releaseOffscreenTarget();

    sk_sp<GrDirectContext> fContext;
    GrBackendTexture fOffscreenTexture;
    sk_sp<SkSurface> fOffscreenSurface;
    sk_sp<SkImage> fOffscreenImage;
};

#endif  // GANESH_BACKEND_BASE_H
