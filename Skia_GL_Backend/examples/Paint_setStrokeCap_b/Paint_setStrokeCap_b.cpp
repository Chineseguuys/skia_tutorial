#include "../../Effect.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPathBuilder.h"

class Paint_setStrokeCap_b : public Effect {
public:
    Paint_setStrokeCap_b() = default;
    ~Paint_setStrokeCap_b() = default;

    void draw(SkCanvas* canvas) override {
        SkPaint paint;
        paint.setStyle(SkPaint::kStroke_Style);
        paint.setStrokeWidth(20);
        SkPath path = SkPathBuilder()
                    .moveTo(30, 20)
                    .lineTo(40, 40)
                    .conicTo(70, 20, 100, 20, .707f)
                    .detach();
        for (SkPaint::Join j : { SkPaint::kMiter_Join, SkPaint::kRound_Join, SkPaint::kBevel_Join } ) {
            paint.setStrokeJoin(j);
            canvas->drawPath(path, paint);
            canvas->translate(0, 70);
        }
    }
};

extern "C" {
    Effect* createEffect() {
        return new Paint_setStrokeCap_b{};
    }
}