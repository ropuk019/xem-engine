#include "render/TextDraw.h"

#define STB_EASY_FONT_IMPLEMENTATION
#include "stb_easy_font.h"

namespace xem {

Vec2 TextDraw::measure(const std::string& text, float fontSize) {
    float scale = fontSize / NATIVE_LINE;
    std::string mutableText = text;
    int w = stb_easy_font_width(mutableText.data());
    int h = stb_easy_font_height(mutableText.data());
    return {w * scale, h * scale};
}

void TextDraw::draw(Image& img, float x, float yTop, const std::string& text,
                    float fontSize, const Vec4& color) {
    if (text.empty()) return;
    float scale = fontSize / NATIVE_LINE;

    // Worst-case buffer: the header estimates ~270 bytes/char.
    std::vector<unsigned char> buffer(text.size() * 320 + 256);
    std::string mutableText = text;
    int quads = stb_easy_font_print(0, 0, mutableText.data(), nullptr,
                                    buffer.data(), (int)buffer.size());

    for (int q = 0; q < quads; ++q) {
        float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
        for (int k = 0; k < 4; ++k) {
            const unsigned char* vp = buffer.data() + (q * 4 + k) * 16;
            const float* v = reinterpret_cast<const float*>(vp);
            minX = std::min(minX, v[0]);
            maxX = std::max(maxX, v[0]);
            minY = std::min(minY, v[1]);
            maxY = std::max(maxY, v[1]);
        }
        int x0 = (int)std::floor(x + minX * scale);
        int y0 = (int)std::floor(yTop + minY * scale);
        int x1 = (int)std::ceil(x + maxX * scale);
        int y1 = (int)std::ceil(yTop + maxY * scale);
        if (x1 >= 0 && y1 >= 0 && x0 < img.w && y0 < img.h)
            img.fillRect(x0, y0, x1, y1, color);
    }
}

} // namespace xem
