#include "../../Effect.h"
#include "include/core/SkCanvas.h"
#include <array>


class Matrix_mapHomogeneousPoints : public Effect {
public:
    Matrix_mapHomogeneousPoints() {}
    ~Matrix_mapHomogeneousPoints() {}

    void draw(SkCanvas* canvas) override {
        SkPoint3 src[] = {{3, 3, 1}, {8, 2, 2}, {5, 0, 4}, {0, 1, 3},
                      {3, 7, 1}, {8, 6, 2}, {5, 4, 4}, {0, 5, 3}};

        static constexpr auto lines = std::to_array<int>(
                {0, 1, 1, 2, 2, 3, 3, 0, 4, 5,
                    5, 6, 6, 7, 7, 4, 0, 4, 1, 
                    5, 2, 6, 3, 7});

        auto debugster = [=](SkSpan<const SkPoint3> src) -> void {
            for (size_t i = 0; i < lines.size(); i += 2) {
                const SkPoint3& s = src[lines[i]];
                const SkPoint3& e = src[lines[i + 1]];
                SkPaint paint;
                paint.setARGB(77, 23, 99, 154);
                canvas->drawLine(s.fX / s.fZ, s.fY / s.fZ, e.fX / e.fZ, e.fY / e.fZ, paint);
            }
        };
        canvas->save();
        canvas->translate(5, 5);
        canvas->scale(15, 15);
        debugster(src);
        canvas->restore();
        canvas->translate(128, 128);
        SkMatrix matrix;
        matrix.setAll(15, 0, 0, 0, 15, 0, -0.08f, 0.04f, 1);
        matrix.mapHomogeneousPoints(src, src);
        debugster(src);
    }
};


extern "C" {
    Effect* createEffect() {
        return new Matrix_mapHomogeneousPoints();
    }
}