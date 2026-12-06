#include "../../Effect.h"
#include "include/core/SkCanvas.h"
#include "include/private/base/SkPoint_impl.h"


class Matrix_postConcat : public Effect {
public:
    Matrix_postConcat()  = default;
    ~Matrix_postConcat() = default;

    void draw(SkCanvas* canvas) override {
        SkMatrix matrix;
        SkPoint perspect[4] = {{50, 10}, {180, 40}, {236, 176}, {10, 206}};
        SkPoint bitmapBounds[4];
        SkRect::Make(source.bounds()).toQuad(bitmapBounds);
        matrix.setPolyToPoly(bitmapBounds, perspect, 4);
        matrix.postConcat(matrix);
        canvas->concat(matrix);
        canvas->drawImage(image, 0, 0);
    }
};

extern "C" {
    Effect* createEffect() {
        return new Matrix_postConcat{};
    }
}