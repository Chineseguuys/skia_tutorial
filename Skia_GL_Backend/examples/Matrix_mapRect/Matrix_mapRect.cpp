#include "../../Effect.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"

class Matrix_mapRect : public Effect {
public:
    Matrix_mapRect() = default;
    ~Matrix_mapRect() = default;

#if 0
    void draw(SkCanvas* canvas) override {
        SkPaint paint;
        paint.setAntiAlias(true);
        SkMatrix matrix;
        matrix.setRotate(15, 128, 128);
        SkRect rotatedBounds, bounds = {40, 50, 190, 200};
        matrix.mapRect(&rotatedBounds, bounds );
        paint.setColor(SK_ColorGRAY);
        canvas->drawRect(rotatedBounds, paint);
        canvas->concat(matrix);
        paint.setColor(SK_ColorRED);
        canvas->drawRect(bounds, paint);
    }
#endif

    void draw(SkCanvas* canvas) override {
        SkRect rect{110, 50, 180, 100};
        SkMatrix matrix;
        matrix.setRotate(50, 28, 28);
        SkRect mapped = matrix.mapRect(rect);
        SkPaint paint;
        paint.setAntiAlias(true);
        paint.setStyle(SkPaint::kStroke_Style);
        paint.setColor(SK_ColorBLUE);
        canvas->drawRect(rect, paint);
        paint.setColor(SK_ColorRED);
        canvas->drawRect(mapped, paint);
        canvas->concat(matrix);
        paint.setColor(SK_ColorYELLOW);
        canvas->drawRect(rect, paint);
    }
};



extern "C" {
    Effect* createEffect() {
        return new Matrix_mapRect{};
    }
}