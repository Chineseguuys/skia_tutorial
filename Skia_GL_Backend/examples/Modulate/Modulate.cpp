#include "../../Effect.h"
#include "include/core/SkCanvas.h"
#include "include/effects/SkGradient.h"
#include "include/core/SkFont.h"

class Modulate : public Effect {
public:
    Modulate() = default;
    ~Modulate() = default;

    void draw(SkCanvas* canvas) override {
        auto drawSquare = [=](int dx, int dy, SkBlendMode mode, const char* label) -> void {
            const SkColor4f colors[] = { SkColors::kBlack, SkColors::kWhite };
            const SkPoint horz[] = { { 0, 0 }, { 128, 0 } };
            SkPaint paint;
            paint.setShader(SkShaders::LinearGradient(horz, {{colors, {}, SkTileMode::kClamp}, {}}));
            paint.setBlendMode(mode);
            canvas->translate(dx, dy);
            canvas->drawRect({0, 0, 128, 128}, paint);
            paint.setBlendMode(SkBlendMode::kXor);
            // SkFont后不再nt = SkFont(fontMgr->matchFamilyStyle(nullptr, {}));
            SkFont font = SkFont(fontMgr->legacyMakeTypeface(nullptr, {}), 10);
            // canvas->drawString(label, 40, 100, font, paint);
        };
        drawSquare(0, 0, SkBlendMode::kSrc, "destination");
        drawSquare(128, 0, SkBlendMode::kSrc, "");
        drawSquare(0, 128, SkBlendMode::kSrc, "");
        canvas->translate(-128, -128);
        canvas->rotate(90, 0, 128);
        drawSquare(0, 0, SkBlendMode::kSrc, "source");
        drawSquare(0, -128, SkBlendMode::kModulate, "modulate");
        drawSquare(-128, 0, SkBlendMode::kMultiply, "multiply");
    }
};


extern "C" {
    Effect* createEffect() {
        return new Modulate{};
    }
}