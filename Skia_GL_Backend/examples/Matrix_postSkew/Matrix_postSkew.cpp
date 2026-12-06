#include "../../Effect.h"
#include "include/core/SkCanvas.h"


class Matrix_postSkew : public Effect {
public:
    Matrix_postSkew() = default;
    ~Matrix_postSkew() = default;

    void draw(SkCanvas* canvas) override {
        SkMatrix matrix;
        SkPoint perspect[4] = {{50, 10}, {180, 40}, {236, 176}, {10, 206}};
        const std::array<SkPoint, 4> bitmapBounds = SkRect::Make(source.bounds()).toQuad();
        matrix.setPolyToPoly(bitmapBounds, perspect);
        matrix.postSkew(.5f, 0, image->width() >> 1, image->height() >> 1);
        canvas->concat(matrix);
        canvas->drawImage(image, 0, 0);
    }
};

extern "C" {
    Effect* createEffect() {
        return new Matrix_postSkew{};
    }
}