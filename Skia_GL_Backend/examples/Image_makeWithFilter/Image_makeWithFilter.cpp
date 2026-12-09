#include "../../Effect.h"
#include "include/core/SkColor.h"
#include "include/core/SkImage.h"
// if use gpu for image filter, we need to include this header
#include "include/gpu/ganesh/SkImageGanesh.h"
#include "include/core/SkImageFilter.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"
#include "include/effects/SkImageFilters.h"
#include "include/core/SkPoint.h"

#include <cmath>

class Image_makeWithFilter : public Effect {
public:
    Image_makeWithFilter() : Effect() {}

    void initialize(uint32_t canvasWidth, uint32_t canvasHeight) override {
        Effect::initialize(canvasWidth, canvasHeight);
    }

    void draw(SkCanvas* canvas) override {
        // 原版这个 example 用 REG_FIDDLE 注册（DURATION=0），本质是静态图，frame 只是 fiddle 的固定入参。
        // 这里改用 duration 驱动阴影偏移：显示循环里它是自启动以来的累计秒数，与刷新率无关；
        // 对一个 4 秒周期取模，让偏移随时间增长后循环，避免无限增长把图像推出画布。
        constexpr float kCycleSeconds = 4.0f;
        const float elapsed = std::fmod(static_cast<float>(duration), kCycleSeconds);
        sk_sp<SkImageFilter> shadowFilter = SkImageFilters::DropShadow(
            -10.0f * elapsed, 5.0f * elapsed, 3.0f, 3.0f, SK_ColorBLUE, nullptr
        );
        sk_sp<SkImageFilter> offsetFilter = SkImageFilters::Offset(40, 40, shadowFilter, nullptr);
        SkIRect subset = image->bounds();
        SkIRect clipBounds = image->bounds();
        clipBounds.outset(60, 60);
        SkIRect outSubset;
        SkIPoint offset;
        sk_sp<SkImage> filtered;
        if (auto rContext = canvas->recordingContext()) {
            // render in gpu
            filtered = SkImages::MakeWithFilter(
                rContext, image, offsetFilter.get(),
                subset, clipBounds,
                &outSubset, &offset
            );
        } else {
            // render in cpu
            filtered = SkImages::MakeWithFilter(
                image, offsetFilter.get(),
                subset, clipBounds, &outSubset, &offset
            );
        }

        SkPaint paint;
        paint.setAntiAlias(true);
        paint.setStyle(SkPaint::kStroke_Style);
        canvas->drawLine(0, 0, offset.fX, offset.fY, paint);
        canvas->translate(offset.fX, offset.fY);
        canvas->drawImage(filtered, 0, 0);
        canvas->drawRect(SkRect::Make(outSubset), paint);
    }
};



extern "C" {
    Effect* createEffect() {
        return new Image_makeWithFilter();
    }
}