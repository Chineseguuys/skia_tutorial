#include "GaneshBackendBase.h"

#include <spdlog/spdlog.h>

#include "skia/include/core/SkCanvas.h"
#include "skia/include/core/SkColorSpace.h"
#include "skia/include/core/SkSurfaceProps.h"
#include "skia/include/gpu/ganesh/GrDirectContext.h"
#include "skia/include/gpu/ganesh/SkImageGanesh.h"
#include "skia/include/gpu/ganesh/SkSurfaceGanesh.h"

bool GaneshBackendBase::setupExampleResources(const SkBitmap&, const DrawOptions&) {
    return true;
}

bool GaneshBackendBase::createOffscreenTarget(int width, int height) {
    if (!fContext) {
        spdlog::error("[{}:{}] can not get direct context!", __FUNCTION__, __LINE__);
        return false;
    }
    this->releaseOffscreenTarget();

    fOffscreenTexture = fContext->createBackendTexture(
        width,
        height,
        kBGRA_8888_SkColorType,
        SkColors::kTransparent,
        skgpu::Mipmapped::kNo,
        GrRenderable::kYes,
        GrProtected::kNo,
        nullptr,
        nullptr,
        "Offscreen Texture");
    if (!fOffscreenTexture.isValid()) {
        spdlog::error("[{}:{}] can not create backend texture!", __FUNCTION__, __LINE__);
        return false;
    }

    SkImageInfo info = SkImageInfo::Make(width, height, kBGRA_8888_SkColorType, kPremul_SkAlphaType);
    SkSurfaceProps surfaceProps;
    fOffscreenSurface = SkSurfaces::WrapBackendTexture(
        fContext.get(),
        fOffscreenTexture,
        kTopLeft_GrSurfaceOrigin,
        0,
        info.colorType(),
        info.refColorSpace(),
        &surfaceProps);
    if (!fOffscreenSurface) {
        spdlog::error("[{}:{}] can not create sk surface from backend texture!", __FUNCTION__, __LINE__);
        this->releaseOffscreenTarget();
        return false;
    }

    // 用 Borrow 而不是 Adopt：纹理仍由 fOffscreenTexture 持有，退出时统一 deleteBackendTexture
    fOffscreenImage = SkImages::BorrowTextureFrom(
        fContext.get(),
        fOffscreenTexture,
        kTopLeft_GrSurfaceOrigin,
        info.colorType(),
        info.alphaType(),
        info.refColorSpace());
    if (!fOffscreenImage) {
        spdlog::error("[{}:{}] can not wrap offscreen texture to image!", __FUNCTION__, __LINE__);
        this->releaseOffscreenTarget();
        return false;
    }
    return true;
}

void GaneshBackendBase::composite(SkSurface* presentTarget) {
    if (!fContext || !fOffscreenImage || !presentTarget) {
        return;
    }
    fContext->flushAndSubmit(GrSyncCpu::kNo);

    SkCanvas* canvas = presentTarget->getCanvas();
    canvas->clear(SK_ColorWHITE);
    canvas->drawImage(fOffscreenImage, 0, 0);
}

void GaneshBackendBase::sync() {
    if (fContext) {
        fContext->flushAndSubmit(GrSyncCpu::kYes);
    }
}

bool GaneshBackendBase::readPixels(SkSurface* surface, const SkImageInfo& info,
                                   void* dst, size_t rowBytes) {
    if (!surface || !dst) {
        return false;
    }
    SkPixmap pixmap(info, dst, rowBytes);
    return surface->readPixels(pixmap, 0, 0);
}

void GaneshBackendBase::releaseOffscreenTarget() {
    fOffscreenImage.reset();
    fOffscreenSurface.reset();
    if (fContext && fOffscreenTexture.isValid()) {
        fContext->deleteBackendTexture(fOffscreenTexture);
    }
    fOffscreenTexture = GrBackendTexture();
}
