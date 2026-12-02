#include "../../Effect.h"

class MatrixConcat : public Effect {
public:
    MatrixConcat() = default;
    ~MatrixConcat() = default;

    void draw(SkCanvas* canvas) override {
        SkMatrix matrix, matrix2;
        SkPoint perspect[4] = {{50, 10}, {180, 40}, {236, 176}, {10, 206}};
        // const std::array<SkPoint, 4> bitmapBounds = SkRect::Make(image->bounds()).toQuad();
        std::array<SkPoint, 4> bitmapBounds;
        SkRect::Make(image->bounds()).toQuad(bitmapBounds.data());
        matrix.setPolyToPoly(bitmapBounds.data(), perspect, 4);
        matrix2.setPolyToPoly(perspect, bitmapBounds.data(), 4);
        canvas->concat(matrix * matrix2);
        canvas->drawImage(image, 0, 0);
    }
};

extern "C" {
    Effect* createEffect() {
        return new MatrixConcat();
    }
}