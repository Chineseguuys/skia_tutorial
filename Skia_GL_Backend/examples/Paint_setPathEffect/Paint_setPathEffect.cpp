#include "../../Effect.h"
#include "include/core/SkCanvas.h"
#include "include/effects/SkDiscretePathEffect.h"

class Paint_setPathEffect : public Effect {
public:
    Paint_setPathEffect() = default;
    ~Paint_setPathEffect() = default;

    void draw(SkCanvas* canvas) override {
        SkPaint paint;
        paint.setPathEffect(SkDiscretePathEffect::Make(3, 5));
        canvas->drawRect(SkRect::MakeXYWH(40, 40, 175, 175), paint);
    }
};


extern "C" {
    Effect* createEffect() {
        return new Paint_setPathEffect{};
    }
}