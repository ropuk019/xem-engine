#include "anim/Anim.h"

namespace xem {

Vec3 AnimTrack::sample(float time) const {
    if (keys.empty()) return {};
    if (keys.size() == 1) return keys[0].value;
    if (time <= keys.front().t) return keys.front().value;
    if (time >= keys.back().t) return keys.back().value;
    for (size_t i = 0; i + 1 < keys.size(); ++i) {
        if (time >= keys[i].t && time <= keys[i + 1].t) {
            float span = keys[i + 1].t - keys[i].t;
            float a = span > 1e-6f ? (time - keys[i].t) / span : 0;
            return Vec3::lerp(keys[i].value, keys[i + 1].value, a);
        }
    }
    return keys.back().value;
}

std::vector<AnimClip> parseAnimClips(const JVal& arr) {
    std::vector<AnimClip> clips;
    if (!arr.isArray()) return clips;
    for (const JVal& cj : arr.a) {
        AnimClip clip;
        clip.name = cj.find("name") ? cj.find("name")->asString() : "clip";
        clip.length = cj.find("length") ? cj.find("length")->asFloat(1) : 1;
        clip.loop = cj.find("loop") ? cj.find("loop")->asBool(true) : true;
        if (const JVal* tracks = cj.find("tracks")) {
            for (const JVal& tj : tracks->a) {
                AnimTrack tr;
                tr.target = tj.find("target") ? tj.find("target")->asString() : "";
                tr.property = tj.find("property") ? tj.find("property")->asString() : "position";
                if (const JVal* keys = tj.find("keys")) {
                    for (const JVal& kj : keys->a) {
                        AnimKey k;
                        k.t = kj.find("t") ? kj.find("t")->asFloat() : 0;
                        if (const JVal* v = kj.find("v"); v && v->isArray() && v->a.size() >= 3)
                            k.value = {v->a[0].asFloat(), v->a[1].asFloat(), v->a[2].asFloat()};
                        tr.keys.push_back(k);
                    }
                }
                clip.tracks.push_back(std::move(tr));
            }
        }
        if (const JVal* evs = cj.find("events"))
            for (const JVal& e : evs->a)
                clip.events.push_back({e.find("t") ? e.find("t")->asFloat() : 0,
                                       e.find("name") ? e.find("name")->asString() : ""});
        clips.push_back(std::move(clip));
    }
    return clips;
}

void AnimSystem::play(AnimatorComp& anim, const std::string& clip, float crossfade) {
    if (anim.clip == clip) return;
    anim.prevClip = anim.clip;
    anim.prevTime = anim.time;
    anim.blend = 0;
    anim.blendDuration = crossfade;
    anim.clip = clip;
    anim.time = 0;
    anim.playing = true;
}

const AnimClip* AnimSystem::findClip(const std::vector<AnimClip>& clips,
                                     const std::string& name) const {
    for (const AnimClip& c : clips) if (c.name == name) return &c;
    return nullptr;
}

void AnimSystem::sampleInto(const AnimClip& clip, float time,
                            std::unordered_map<std::string, Vec3>& out) const {
    for (const AnimTrack& tr : clip.tracks) {
        if (tr.target.empty()) continue;
        out[tr.target + "|" + tr.property] = tr.sample(time);
    }
}

void AnimSystem::update(Scene& scene, const std::vector<AnimClip>& clips, float dt) {
    events.clear();
    for (Entity e : scene.registry.allEntities()) {
        auto* anim = scene.registry.get<AnimatorComp>(e);
        if (!anim || !anim->playing || anim->clip.empty()) continue;
        const AnimClip* clip = findClip(clips, anim->clip);
        if (!clip) continue;

        float prevTime = anim->time;
        anim->time += dt * anim->speed;
        if (clip->loop) {
            if (clip->length > 0) anim->time = std::fmod(anim->time, clip->length);
        } else if (anim->time > clip->length) {
            anim->time = clip->length;
            anim->playing = false;
        }
        anim->stateTime += dt;

        // Fire events crossed this frame (handles loop wrap).
        for (const AnimEvent& ev : clip->events) {
            bool crossed = anim->time >= ev.t && prevTime < ev.t;
            if (clip->loop && anim->time < prevTime) crossed = ev.t >= prevTime || ev.t <= anim->time;
            if (crossed) events.push_back({e, ev.name});
        }

        std::unordered_map<std::string, Vec3> current, previous;
        sampleInto(*clip, anim->time, current);
        float alpha = 1.0f;
        if (!anim->prevClip.empty() && anim->blend < 1.0f) {
            anim->blend = std::min(1.0f, anim->blend + dt / std::max(0.001f, anim->blendDuration));
            alpha = anim->blend;
            if (const AnimClip* prev = findClip(clips, anim->prevClip)) {
                float pt = anim->prevTime + dt * anim->speed;
                if (prev->loop && prev->length > 0) pt = std::fmod(pt, prev->length);
                sampleInto(*prev, pt, previous);
            }
            if (anim->blend >= 1.0f) anim->prevClip.clear();
        }

        for (const auto& [key, value] : current) {
            size_t bar = key.find('|');
            std::string targetName = key.substr(0, bar);
            std::string prop = key.substr(bar + 1);
            Entity target = scene.registry.findByName(targetName);
            if (!target.valid()) continue;
            auto* tr = scene.registry.get<Transform>(target);
            if (!tr) continue;
            Vec3 v = value;
            if (alpha < 1.0f) {
                auto it = previous.find(key);
                if (it != previous.end()) v = Vec3::lerp(it->second, value, alpha);
            }
            if (prop == "position") tr->position = v;
            else if (prop == "rotation") tr->rotation = v;
            else if (prop == "scale") tr->scale = v;
        }
    }
}

void StateMachine::addState(const std::string& name) {
    if (current == "idle" && name != "idle") current = name;
}

void StateMachine::addTransition(Transition t) { transitions.push_back(std::move(t)); }

const std::string& StateMachine::update(float dt) {
    stateTime += dt;
    for (const Transition& t : transitions) {
        if (t.from != "*" && t.from != current) continue;
        bool fire = false;
        if (t.useBool) {
            auto it = bools.find(t.param);
            fire = it != bools.end() && it->second == t.boolValue;
        } else {
            auto it = floats.find(t.param);
            fire = it != floats.end() && it->second >= t.threshold;
        }
        if (fire) {
            current = t.to;
            stateTime = 0;
            break;
        }
    }
    return current;
}

} // namespace xem
