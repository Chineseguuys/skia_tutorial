#include "../../Effect.h"
#include "skia/include/core/SkShader.h"
#include "skia/include/effects/SkGradientShader.h"


class LightenEffect : public Effect {
public:
    LightenEffect() = default;
    ~LightenEffect() = default;

    void draw(SkCanvas* canvas) override {
        canvas->drawImage(image, 0, 0);
        SkColor4f colors[] = { SkColors::kBlack, SkColors::kWhite };
        SkPoint horz[] = { { 0, 0 }, { 256, 0 } };
        SkPaint paint;
        paint.setShader(SkGradientShader::MakeLinear(horz, colors, /*colorSpace=*/nullptr,
                                                     /*pos=*/nullptr, /*count=*/2,
                                                     SkTileMode::kClamp));
        paint.setBlendMode(SkBlendMode::kLighten);
        canvas->drawPaint(paint);
    }
};

extern "C" {
    Effect* createEffect() {
        return new LightenEffect();
    }
}