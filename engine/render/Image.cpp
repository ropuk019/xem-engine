#include "render/Image.h"
#include "core/Fs.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

namespace xem {

void Image::resize(int width, int height) {
    w = std::max(1, width);
    h = std::max(1, height);
    px.assign((size_t)w * h * 4, 0);
}

void Image::clear(u8 r, u8 g, u8 b, u8 a) {
    for (size_t i = 0; i < (size_t)w * h; ++i) {
        px[i * 4 + 0] = r;
        px[i * 4 + 1] = g;
        px[i * 4 + 2] = b;
        px[i * 4 + 3] = a;
    }
}

Vec4 Image::getPixel(int x, int y) const {
    if (x < 0 || y < 0 || x >= w || y >= h) return {};
    size_t i = ((size_t)y * w + x) * 4;
    return {px[i] / 255.f, px[i + 1] / 255.f, px[i + 2] / 255.f, px[i + 3] / 255.f};
}

void Image::fillRect(int x0, int y0, int x1, int y1, const Vec4& c) {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    x0 = clampv(x0, 0, w - 1); x1 = clampv(x1, 0, w - 1);
    y0 = clampv(y0, 0, h - 1); y1 = clampv(y1, 0, h - 1);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
            blendPixel(x, y, c);
}

void Image::strokeRect(int x0, int y0, int x1, int y1, const Vec4& c, int t) {
    fillRect(x0, y0, x1, y0 + t - 1, c);
    fillRect(x0, y1 - t + 1, x1, y1, c);
    fillRect(x0, y0, x0 + t - 1, y1, c);
    fillRect(x1 - t + 1, y0, x1, y1, c);
}

void Image::drawLine2D(int x0, int y0, int x1, int y1, const Vec4& c, int thickness) {
    int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (true) {
        if (thickness <= 1) setPixel(x0, y0, c);
        else fillRect(x0 - thickness / 2, y0 - thickness / 2,
                      x0 + (thickness - 1) / 2, y0 + (thickness - 1) / 2, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

bool Image::savePng(const std::string& path) const {
    fs::makeDirs(fs::dirName(path));
    return stbi_write_png(path.c_str(), w, h, 4, px.data(), w * 4) != 0;
}

bool Image::saveJpg(const std::string& path, int quality) const {
    fs::makeDirs(fs::dirName(path));
    return stbi_write_jpg(path.c_str(), w, h, 4, px.data(), quality) != 0;
}

Result<Image> Image::load(const std::string& path) {
    int x, y, ch;
    stbi_uc* data = stbi_load(path.c_str(), &x, &y, &ch, 4);
    if (!data)
        return Result<Image>::Fail("TEXTURE_LOAD_FAILED", "stb failed to load image: " + path,
                                   "Use PNG or JPEG. Verify the file is a valid image.");
    Image img(x, y);
    std::memcpy(img.px.data(), data, (size_t)x * y * 4);
    stbi_image_free(data);
    return Result<Image>::Ok(std::move(img));
}

Result<Image> Image::loadFromMemory(const std::vector<u8>& bytes) {
    int x, y, ch;
    stbi_uc* data = stbi_load_from_memory(bytes.data(), (int)bytes.size(), &x, &y, &ch, 4);
    if (!data) return Result<Image>::Fail("TEXTURE_LOAD_FAILED", "Invalid image bytes.");
    Image img(x, y);
    std::memcpy(img.px.data(), data, (size_t)x * y * 4);
    stbi_image_free(data);
    return Result<Image>::Ok(std::move(img));
}

} // namespace xem
