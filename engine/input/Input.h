#pragma once
#include "core/Json.h"
#include "core/Math.h"

namespace xem {

// Input state. In headless/playtest runs input is injected via setKey /
// setPointer; the same API is fed by a window backend on desktop/Android.
class InputState {
public:
    struct Touch { int id = 0; float x = 0, y = 0; bool active = false; };

    std::unordered_map<std::string, bool> keys;       // currently down
    std::unordered_map<std::string, bool> pressed;    // went down this frame
    std::unordered_map<std::string, bool> released;   // went up this frame
    Vec2 pointer{0, 0};
    bool pointerDown = false;
    std::vector<Touch> touches;

    // action name -> physical key names, from manifest input.actions
    std::unordered_map<std::string, std::vector<std::string>> actions;

    void configureActions(const JVal& inputDoc) {
        actions.clear();
        const JVal* list = inputDoc.find("actions");
        if (!list) return;
        for (const JVal& a : list->a) {
            std::string name = a.find("name") ? a.find("name")->asString() : "";
            if (name.empty()) continue;
            std::vector<std::string> ks;
            if (const JVal* keys = a.find("keys"))
                for (const JVal& k : keys->a) ks.push_back(normalizeKey(k.asString()));
            actions[name] = std::move(ks);
        }
    }

    static std::string normalizeKey(std::string k) {
        if (k == "ArrowUp") return "Up";
        if (k == "ArrowDown") return "Down";
        if (k == "ArrowLeft") return "Left";
        if (k == "ArrowRight") return "Right";
        if (k == "Spacebar") return "Space";
        if (k == "LeftMouse" || k == "Mouse0" || k == "MouseLeft") return "LeftMouse";
        std::transform(k.begin(), k.end(), k.begin(), [](unsigned char c) { return std::toupper(c); });
        return k;
    }

    void setKey(const std::string& rawKey, bool down) {
        std::string k = normalizeKey(rawKey);
        bool was = keys[k];
        keys[k] = down;
        if (down && !was) pressed[k] = true;
        if (!down && was) released[k] = true;
    }

    void setPointer(float x, float y, bool down) {
        pointer = {x, y};
        pointerDown = down;
    }

    bool keyDown(const std::string& k) const {
        auto it = keys.find(normalizeKey(k));
        return it != keys.end() && it->second;
    }
    bool keyPressed(const std::string& k) const {
        auto it = pressed.find(normalizeKey(k));
        return it != pressed.end() && it->second;
    }

    bool actionDown(const std::string& action) const {
        auto it = actions.find(action);
        if (it == actions.end()) return false;
        for (const std::string& k : it->second) if (keyDown(k)) return true;
        return false;
    }
    bool actionPressed(const std::string& action) const {
        auto it = actions.find(action);
        if (it == actions.end()) return false;
        for (const std::string& k : it->second) if (keyPressed(k)) return true;
        return false;
    }

    // Returns movement vector from MoveForward/Back/Left/Right (or WASD/arrows).
    Vec2 moveAxis() const {
        float x = 0, y = 0;
        if (actionDown("MoveForward") || keyDown("W") || keyDown("Up")) y += 1;
        if (actionDown("MoveBackward") || keyDown("S") || keyDown("Down")) y -= 1;
        if (actionDown("MoveLeft") || keyDown("A") || keyDown("Left")) x -= 1;
        if (actionDown("MoveRight") || keyDown("D") || keyDown("Right")) x += 1;
        Vec2 v{x, y};
        if (v.lengthSq() > 1) v = v.normalized();
        return v;
    }

    void endFrame() {
        pressed.clear();
        released.clear();
    }

    // Clears all held state (used on restart).
    void reset() {
        keys.clear();
        pressed.clear();
        released.clear();
        pointerDown = false;
        touches.clear();
    }
};

} // namespace xem
