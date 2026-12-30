#include "ui/UIRenderer.h"
#include "render/TextDraw.h"

namespace xem {

UIRenderer::Rect UIRenderer::rectFor(const UIElementComp& ui, int W, int H, float s) {
    float w = ui.size.x * s;
    float h = ui.size.y * s;
    float ax = ui.anchor.x * W + ui.position.x * s;
    float ay = ui.anchor.y * H + ui.position.y * s;
    // Element pivot matches its anchor, so (1,1) docks to bottom-right.
    float x = ax - ui.anchor.x * w;
    float y = ay - ui.anchor.y * h;
    return {(int)x, (int)y, (int)w, (int)h};
}

void UIRenderer::draw(Scene& scene, Image& img, Entity hovered, Entity pressed) {
    scale = std::max(0.5f, img.h / 360.0f);
    for (Entity e : scene.registry.allEntities()) {
        auto* ui = scene.registry.get<UIElementComp>(e);
        if (!ui || !ui->visible) continue;
        Rect r = rectFor(*ui, img.w, img.h, scale);

        Vec4 bg = ui->color;
        bool isButton = ui->kind == 2;
        if (isButton && e == hovered) bg = {bg.x + .12f, bg.y + .12f, bg.z + .16f, bg.w};
        if (isButton && e == pressed) bg = {bg.x * .7f, bg.y * .7f, bg.z * .7f, bg.w};

        if (bg.w > 0.01f) {
            img.fillRect(r.x, r.y, r.x + r.w, r.y + r.h, bg);
            if (ui->kind == 0)
                img.strokeRect(r.x, r.y, r.x + r.w, r.y + r.h, {1, 1, 1, .12f}, 1);
            if (isButton)
                img.strokeRect(r.x, r.y, r.x + r.w, r.y + r.h, {0.4f, 0.75f, 1.0f, .8f}, 2);
        }

        if (!ui->text.empty()) {
            float fs = ui->fontSize * scale;
            Vec2 ts = TextDraw::measure(ui->text, fs);
            float tx, ty;
            if (ui->kind == 1) { // label: left aligned, vertically centered
                tx = (float)r.x + 8 * scale;
                ty = r.y + (r.h - ts.y) * .5f;
            } else { // button/panel text centered
                tx = r.x + (r.w - ts.x) * .5f;
                ty = r.y + (r.h - ts.y) * .5f;
            }
            // Simple shadow for readability.
            TextDraw::draw(img, tx + 1, ty + 1, ui->text, fs, {0, 0, 0, .65f});
            TextDraw::draw(img, tx, ty, ui->text, fs, ui->textColor);
        }
    }
}

Entity UIRenderer::hitTest(Scene& scene, float px, float py, int W, int H) const {
    for (Entity e : scene.registry.allEntities()) {
        auto* ui = scene.registry.get<UIElementComp>(e);
        if (!ui || !ui->visible || !ui->interactable || ui->kind != 2) continue;
        Rect r = rectFor(*ui, W, H, scale);
        if (px >= r.x && px <= r.x + r.w && py >= r.y && py <= r.y + r.h) return e;
    }
    return INVALID_ENTITY;
}

} // namespace xem
