#pragma once
#include "core/Math.h"

namespace xem {

struct AudioClip {
    std::string name;
    int sampleRate = 44100;
    int channels = 1;
    std::vector<float> samples; // interleaved

    float duration() const {
        return sampleRate > 0 ? (float)samples.size() / (sampleRate * std::max(1, channels)) : 0;
    }
};

struct AudioPlayOptions {
    float volume = 1.0f;
    float pitch = 1.0f;
    bool loop = false;
    bool spatial = false;
    Vec3 position{0, 0, 0};
    float minDistance = 1.0f;
    float maxDistance = 40.0f;
};

// Software mixer. In headless/recording runs the mixed stereo stream is
// accumulated into `recorded` and exported as WAV (the gameplay video uses
// it). The same mix path would feed a device backend on desktop/Android.
class AudioEngine {
public:
    int sampleRate = 44100;
    float master = 0.85f;
    Vec3 listenerPos{0, 0, 0};
    Vec3 listenerRight{1, 0, 0};
    Vec3 listenerForward{0, 0, 1};
    bool recording = true;
    std::vector<float> recorded; // interleaved stereo

    struct Voice {
        Ref<AudioClip> clip;
        double position = 0; // frames into clip
        float volume = 1, pitch = 1;
        bool loop = false, spatial = false, alive = true;
        Vec3 pos;
        float minD = 1, maxD = 40;
    };

    std::unordered_map<std::string, Ref<AudioClip>> clips;
    std::vector<Voice> voices;
    int voicesPlayed = 0;

    Result<void> loadWav(const std::string& name, const std::string& path);
    void addClip(const std::string& name, AudioClip clip);
    Ref<AudioClip> get(const std::string& name);

    int play(const std::string& clipName, const AudioPlayOptions& opts = {});
    void stopAll();
    void setListener(Vec3 pos, Vec3 forward, Vec3 up);

    // Advances all voices by dt and appends mixed stereo to `recorded`.
    void advance(float dt);
    // Mixes `frames` stereo frames into out (must have 2*frames capacity).
    void mixFrames(int frames, float* out);

    static Result<void> saveWav(const std::string& path, const std::vector<float>& stereo,
                                int sampleRate);
    static AudioClip synthesize(const std::string& kind, float frequency = 440,
                                float duration = 0.2f, int rate = 44100);
};

} // namespace xem
