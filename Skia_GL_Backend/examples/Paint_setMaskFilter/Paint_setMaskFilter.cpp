#include "../../Effect.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkBlurTypes.h"

class Paint_setMaskFilter : public Effect {
public:
    Paint_setMaskFilter() = default;
    ~Paint_setMaskFilter() = default;

    void draw(SkCanvas* canvas) override {
        SkPaint paint;
        paint.setStyle(SkPaint::kStroke_Style);
        paint.setStrokeWidth(10);
        paint.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, 10));
        canvas->drawRect(SkRect::MakeXYWH(40, 40, 175, 175), paint);
    }
};

extern "C" {
    Effect* createEffect() {
        return new Paint_setMaskFilter{};
    }
}