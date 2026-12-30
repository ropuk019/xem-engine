#pragma once
#include "scene/Scene.h"

namespace xem {

struct AnimKey {
    float t = 0;
    Vec3 value{0, 0, 0};
};

struct AnimTrack {
    std::string target;   // entity name
    std::string property; // position | rotation | scale
    std::vector<AnimKey> keys;

    Vec3 sample(float time) const;
};

struct AnimEvent {
    float t = 0;
    std::string name;
};

struct AnimClip {
    std::string name;
    float length = 1.0f;
    bool loop = true;
    std::vector<AnimTrack> tracks;
    std::vector<AnimEvent> events;
};

std::vector<AnimClip> parseAnimClips(const JVal& animationsArray);

// Advances Animator components, samples clips, crossfades between clips and
// queues animation events when playback crosses event times.
class AnimSystem {
public:
    struct FiredEvent { Entity entity; std::string name; };
    std::vector<FiredEvent> events;

    static void play(AnimatorComp& anim, const std::string& clip, float crossfade = 0.2f);
    void update(Scene& scene, const std::vector<AnimClip>& clips, float dt);

private:
    const AnimClip* findClip(const std::vector<AnimClip>& clips, const std::string& name) const;
    void sampleInto(const AnimClip& clip, float time,
                    std::unordered_map<std::string, Vec3>& out) const;
};

// Generic finite state machine with float/bool parameters and timed
// transitions. Used by gameplay AI and animation controllers.
class StateMachine {
public:
    struct Transition {
        std::string from;          // state name or "*"
        std::string to;
        std::string param;
        float threshold = 0;       // for float params: >= threshold
        bool useBool = false;
        bool boolValue = true;
        float blendTime = 0.2f;
    };

    std::string current = "idle";
    float stateTime = 0;
    std::unordered_map<std::string, float> floats;
    std::unordered_map<std::string, bool> bools;
    std::vector<Transition> transitions;

    void addState(const std::string& name);
    void addTransition(Transition t);
    void setFloat(const std::string& k, float v) { floats[k] = v; }
    void setBool(const std::string& k, bool v) { bools[k] = v; }
    // Advances stateTime and evaluates transitions; returns current state.
    const std::string& update(float dt);
};

} // namespace xem
