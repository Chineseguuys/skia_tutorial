#include "../../Effect.h"
#include "include/core/SkCanvas.h"


class Matrix_mapPoints : public Effect {
public:
    Matrix_mapPoints() {}
    ~Matrix_mapPoints() {}

    void draw(SkCanvas* canvas) override {
        SkMatrix matrix;
        matrix.reset();
        const int count = 4;
        SkPoint src[count];
        matrix.mapRectToQuad(src, {40, 70, 180, 220} );
        SkPaint paint;
        paint.setARGB(154, 23, 99, 154);
        // paint.setStrokeWidth(4.0f);
        for (int i = 0; i < 10; ++i) {
            SkPoint dst[count];
            matrix.mapPoints(dst, src);
            canvas->drawPoints(SkCanvas::kPolygon_PointMode, dst, paint);
            matrix.preRotate(35, 128, 128);
        }
    }
};


extern "C" {
    Effect* createEffect() {
        return new Matrix_mapPoints{};
    }
}