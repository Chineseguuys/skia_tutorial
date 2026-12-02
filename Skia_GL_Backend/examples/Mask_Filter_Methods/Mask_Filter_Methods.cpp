#include "../../Effect.h"
#include "include/core/SkBlurTypes.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRect.h"

class MaskFilterMethods : public Effect {
public:
    MaskFilterMethods() = default;
    ~MaskFilterMethods() = default;

    void draw(SkCanvas* canvas) override {
        SkPaint paint;
        paint.setMaskFilter(SkMaskFilter::MakeBlur(kSolid_SkBlurStyle, 3.0f));
        canvas->drawRect(SkRect::MakeXYWH(40, 40, 175, 175), paint);
    }
};

extern "C" {
    Effect* createEffect() {
        return new MaskFilterMethods();
    }
}