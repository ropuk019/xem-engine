#pragma once
#include "scene/Scene.h"
#include "render/Image.h"

namespace xem {

// Immediate-mode screen-space UI drawn from UIElement components. The same
// rect math is used for input hit-testing, so what is drawn is clickable.
class UIRenderer {
public:
    float scale = 1.0f;

    struct Rect { int x, y, w, h; };

    static Rect rectFor(const UIElementComp& ui, int screenW, int screenH, float scale);
    void draw(Scene& scene, Image& img, Entity hovered = INVALID_ENTITY,
              Entity pressed = INVALID_ENTITY);
    Entity hitTest(Scene& scene, float pixelX, float pixelY, int screenW, int screenH) const;
};

} // namespace xem
