#include "../../Effect.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkRRect.h"


class Matrix_mapVectors : public Effect {
public:
    Matrix_mapVectors() = default;
    ~Matrix_mapVectors() = default;

    void draw(SkCanvas* canvas) override {
        SkPaint paint;
        paint.setAntiAlias(true);
        paint.setStyle(SkPaint::kStroke_Style);
        SkMatrix matrix;
        matrix.reset();
        const SkVector radii[] = {{8, 4}, {9, 1}, {6, 2}, {7, 3}};
        for (int i = 0; i < 4; ++i) {
            SkVector rScaled[4];
            matrix.preScale(1.5f, 2.f);
            matrix.mapVectors(rScaled, radii);
            SkRRect rrect;
            rrect.setRectRadii({20, 20, 180, 70}, rScaled);
            canvas->drawRRect(rrect, paint);
            canvas->translate(0, 60);
        }
    }
};


extern "C" {
    Effect* createEffect() {
        return new Matrix_mapVectors{};
    }
}