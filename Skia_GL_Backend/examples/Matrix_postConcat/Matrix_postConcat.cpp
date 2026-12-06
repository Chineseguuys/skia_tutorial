#include "../../Effect.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPoint.h"
#include "include/core/SkSpan.h"


class Matrix_postConcat : public Effect {
public:
    Matrix_postConcat()  = default;
    ~Matrix_postConcat() = default;

    void draw(SkCanvas* canvas) override {
        SkMatrix matrix;
        SkPoint perspect[4] = {{50, 10}, {180, 40}, {236, 176}, {10, 206}};
        SkPoint bitmapBounds[4];
        SkRect::Make(source.bounds()).toQuad(bitmapBounds);
        // 新版去掉了带 count 参数的重载，改为 setPolyToPoly(SkSpan<const SkPoint>, SkSpan<const SkPoint>)，
        // 两个 span 长度必须相等且不超过 4（这里正好各 4 个点，语义与旧版 count=4 一致）
        matrix.setPolyToPoly(SkSpan<const SkPoint>(bitmapBounds, 4),
                             SkSpan<const SkPoint>(perspect, 4));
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