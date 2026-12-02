#include "../../Effect.h"

class Luminosity : public Effect {
public:
    Luminosity() = default;
    ~Luminosity() = default;

    void draw(SkCanvas* canvas) override {
        canvas->drawImage(image, 0, 0);
        canvas->drawColor(0xFF00FF00, SkBlendMode::kLuminosity);
    }
};

extern "C" {
    Effect* createEffect() {
        return new Luminosity();
    }
}