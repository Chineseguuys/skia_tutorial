#include "../../Effect.h"
#include "include/core/SkCanvas.h"


class Matrix_postRotate : public Effect {
public:
    Matrix_postRotate() = default;
    ~Matrix_postRotate() = default;

    void draw(SkCanvas* canvas) override {
        SkMatrix matrix;
        SkPoint perspect[4] = {{50, 10},
            {180, 40},
            {236, 176},
            {10, 206}};
        const std::array<SkPoint, 4> bitmapBounds = SkRect::Make(source.bounds()).toQuad();
        matrix.setPolyToPoly(bitmapBounds, perspect);
        matrix.postRotate(45, source.width() / 2, source.height() / 2);
        canvas->concat(matrix);
        canvas->drawImage(image, 0, 0);
    }
};


extern "C" {
    Effect* createEffect() {
        return new Matrix_postRotate{};
    }
}