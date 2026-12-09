#include "../../Effect.h"
#include "include/core/SkCanvas.h"
#include "include/effects/SkGradient.h"

class Multiply : public Effect {
public:
    Multiply() = default;
    ~Multiply() = default;

    void draw(SkCanvas* canvas) override {
        canvas->drawImage(image, 0, 0);
        canvas->drawImage(image, 128, 0);
        canvas->drawImage(image, 0, 128);
        canvas->drawImage(image, 128, 128);
        SkPaint paint;
        paint.setBlendMode(SkBlendMode::kDstATop);
        SkColor4f alphas[] = { SkColors::kBlack, SkColors::kTransparent };
        SkPoint vert[] = { { 0, 0 }, { 0, 256 } };
        paint.setShader(SkShaders::LinearGradient(vert, {{alphas, {}, SkTileMode::kClamp}, {}}));
        canvas->drawPaint(paint);
        canvas->clipRect( { 30, 30, 226, 226 } );
        canvas->drawColor(0x80bb9977, SkBlendMode::kMultiply);
    }
};


extern "C" {
    Effect* createEffect() {
        return new Multiply{};
    }
}