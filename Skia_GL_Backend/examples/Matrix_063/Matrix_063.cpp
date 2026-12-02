#include "../../Effect.h"
#include "include/core/SkRect.h"

class Matrix063 : public Effect {
public:
    Matrix063() = default;
    ~Matrix063() = default;

    void draw(SkCanvas* canvas) override {
        SkMatrix matrix;
        SkPoint perspect[4] = {{50, 10}, {180, 40}, {236, 176}, {10, 206}};
        std::array<SkPoint, 4> bitmapBounds;
        SkRect::Make(image->bounds()).toQuad(bitmapBounds.data());
        matrix.setPolyToPoly(bitmapBounds.data(), perspect, 4);
        matrix.postScale(1, 0.5f);
        canvas->concat(matrix);
        canvas->drawImage(image, 0, 0);
    }
};

extern "C" {
    Effect* createEffect() {
        return new Matrix063();
    }
}