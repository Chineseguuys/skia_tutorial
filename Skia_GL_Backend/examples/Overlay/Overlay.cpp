#include "../../Effect.h"
#include "include/core/SkCanvas.h"
#include "include/effects/SkGradient.h"

class Overlay : public Effect {
public:
    Overlay() = default;
    ~Overlay() = default;

    void draw(SkCanvas* canvas) override {
        SkColor4f colors[] = { SkColors::kRed, SkColors::kBlue };
        SkPoint horz[] = { { 0, 0 }, { 256, 0 } };
        SkPaint paint;
        paint.setShader(SkShaders::LinearGradient(horz, {{colors, {}, SkTileMode::kClamp}, {}}));
        canvas->drawPaint(paint);
        paint.setBlendMode(SkBlendMode::kDstATop);
        SkColor4f alphas[] = { SkColors::kBlack, SkColors::kTransparent };
        SkPoint vert[] = { { 0, 0 }, { 0, 256 } };
        paint.setShader(SkShaders::LinearGradient(vert, {{alphas, {}, SkTileMode::kClamp}, {}}));
        canvas->drawPaint(paint);
        canvas->clipRect( { 30, 30, 226, 226 } );
        canvas->drawColor(SkColorSetA(SK_ColorGREEN, 128), SkBlendMode::kOverlay);
    }
};

extern "C" {
    Effect* createEffect() {
        return new Overlay{};
    }
}