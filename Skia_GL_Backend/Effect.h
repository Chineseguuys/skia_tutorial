#ifndef _EFFECT_H_
#define _EFFECT_H_

#include "include/core/SkBitmap.h"
#include "include/core/SkSize.h"
#include "include/gpu/GpuTypes.h"
#include "skia/include/core/SkCanvas.h"
#include "skia/include/core/SkImage.h"
#include "skia/include/core/SkFontMgr.h"
#include "skia/include/gpu/ganesh/SkSurfaceGanesh.h"
#include <spdlog/spdlog.h>

#include <string>

extern GrBackendTexture backEndTexture;
extern GrBackendRenderTarget backEndRenderTarget;
extern GrBackendTexture backEndTextureRenderTarget;
extern sk_sp<SkFontMgr> fontMgr;
extern sk_sp<SkTypeface> typeFace;
extern SkBitmap source;
extern sk_sp<SkImage> image;
// 动画时间契约，对应 Skia fiddle 的 tools/fiddle/examples.h：
// duration 是动画累计时长（秒），显示循环里等于自启动以来经过的真实时间；
// frame 是归一化到 [0, 1) 的动画进度，由真实时间驱动，与显示刷新率无关。
extern double duration;
extern double frame;

struct DrawOptions {
    SkISize size;
    bool raster;
    bool gpu;
    bool pdf;
    bool skp;
    bool srgb;
    bool f16;
    bool textOnly;
    bool saveRender;
    bool display;
    int sourceIndex;
    int alphaType;
    skgpu::Mipmapped fMipMapping;

    int offScreenWidth;
    int offScreenHeight;

    skgpu::Mipmapped fOffScreenMipMapping;
    // GPU 后端："gl" 或 "vulkan"
    std::string backend = "gl";
    // 动画一个完整周期的时长（秒）。0 表示不覆盖，使用 Effect::animationDuration() 的值。
    double animationDuration = 0.0;
    // maybe unused
    const char* source;
};

class Effect {
protected:
    uint32_t mCanvasWidth;
    uint32_t mCanvasHeight;
public:
    Effect() : mCanvasWidth(0), mCanvasHeight(0) {}
    virtual ~Effect() {
        spdlog::info("[{}:{}] destroy effect", __FUNCTION__, __LINE__);
    }

    virtual void initialize(uint32_t canvasWidth, uint32_t canvasHeight) {
        mCanvasWidth = canvasWidth;
        mCanvasHeight = canvasHeight;
    }

    /** 本动画一个完整周期的时长（秒），对应 Skia fiddle 的 duration。
        frame 会在这段时长内从 0 走到 1 然后循环。
        从 Skia 移植 animated demo 时，按 REG_FIDDLE_ANIMATED 的 DURATION 参数覆盖它。
    */
    virtual double animationDuration() const { return 1.0; }

    virtual void draw(SkCanvas* canvas) {}
};

#endif // _EFFECT_H_