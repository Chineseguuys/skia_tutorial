#include "../../Effect.h"


class Matrix_invert : public Effect {
    public:
    Matrix_invert() = default;
    ~Matrix_invert() = default;

    void draw(SkCanvas* canvas) override {
        const SkPoint src[] = { { 10, 120}, {120, 120},
                                {120, 10}, {  10, 10} };
        const SkPoint dst[] = { {150, 120}, {200, 100},
                                {240, 30}, { 130, 40} };
        SkPaint paint;
        paint.setAntiAlias(true);
        SkMatrix matrix;
        matrix.setPolyToPoly(src, dst, 4);
        canvas->drawPoints(SkCanvas::kPolygon_PointMode, src, paint);
        canvas->drawPoints(SkCanvas::kPolygon_PointMode, dst, paint);
        paint.setColor(SK_ColorBLUE);
        paint.setStrokeWidth(3);
        paint.setStrokeCap(SkPaint::kRound_Cap);
        canvas->drawPoints(SkCanvas::kPoints_PointMode, dst, paint);
        if (matrix.invert(&matrix)) {
            canvas->concat(matrix);
            canvas->drawPoints(SkCanvas::kPoints_PointMode, dst, paint);
        }
    }
};

extern "C" {
    Effect* createEffect() {
        return new Matrix_invert();
    }
}