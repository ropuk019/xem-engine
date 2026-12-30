#pragma once
#include "render/Image.h"

namespace xem {

// Bitmap-ish vector text via stb_easy_font. Native glyphs live on a ~12px
// em square; fontSize is the desired pixel cap/line size.
struct TextDraw {
    static constexpr float NATIVE_LINE = 12.0f;

    static Vec2 measure(const std::string& text, float fontSize);
    static void draw(Image& img, float x, float yTop, const std::string& text,
                     float fontSize, const Vec4& color);
};

} // namespace xem
