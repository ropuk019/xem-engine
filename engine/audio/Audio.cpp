#include "audio/Audio.h"
#include "core/Fs.h"
#include <fstream>
#include <cmath>

namespace xem {

Result<void> AudioEngine::loadWav(const std::string& name, const std::string& path) {
    auto bytesR = fs::readBinary(path);
    if (!bytesR) return Result<void>::Fail("AUDIO_NOT_FOUND", bytesR.error.message);
    const auto& b = bytesR.value;
    if (b.size() < 44 || std::memcmp(b.data(), "RIFF", 4) != 0 ||
        std::memcmp(b.data() + 8, "WAVE", 4) != 0)
        return Result<void>::Fail("AUDIO_INVALID", "Not a RIFF/WAVE file: " + path);

    int channels = 1, rate = 44100, bits = 16;
    const u8* dataPtr = nullptr;
    u32 dataSize = 0;

    size_t off = 12;
    while (off + 8 <= b.size()) {
        char id[5] = {(char)b[off], (char)b[off + 1], (char)b[off + 2], (char)b[off + 3], 0};
        u32 size = (u32)b[off + 4] | ((u32)b[off + 5] << 8) | ((u32)b[off + 6] << 16) |
                   ((u32)b[off + 7] << 24);
        size_t body = off + 8;
        if (std::string(id) == "fmt " && size >= 16) {
            channels = b[body + 2] | (b[body + 3] << 8);
            rate = b[body + 4] | (b[body + 5] << 8) | (b[body + 6] << 16) | (b[body + 7] << 24);
            bits = b[body + 14] | (b[body + 15] << 8);
        } else if (std::string(id) == "data") {
            dataPtr = b.data() + body;
            dataSize = std::min<u32>(size, (u32)(b.size() - body));
        }
        off = body + size + (size & 1); // chunks are word-aligned
    }

    if (!dataPtr || dataSize == 0)
        return Result<void>::Fail("AUDIO_INVALID", "WAV has no data chunk: " + path);

    AudioClip clip;
    clip.name = name;
    clip.sampleRate = rate;
    clip.channels = channels;
    size_t frames = 0;
    if (bits == 16) {
        frames = dataSize / 2 / channels;
        clip.samples.resize(frames * channels);
        for (size_t i = 0; i < frames * channels; ++i) {
            int16_t s = (int16_t)(dataPtr[i * 2] | (dataPtr[i * 2 + 1] << 8));
            clip.samples[i] = s / 32768.0f;
        }
    } else if (bits == 8) {
        frames = dataSize / channels;
        clip.samples.resize(frames * channels);
        for (size_t i = 0; i < frames * channels; ++i)
            clip.samples[i] = (dataPtr[i] - 128) / 128.0f;
    } else {
        return Result<void>::Fail("AUDIO_UNSUPPORTED", "Only 8/16-bit PCM WAV supported.");
    }
    clips[name] = std::make_shared<AudioClip>(std::move(clip));
    return Result<void>::Ok();
}

void AudioEngine::addClip(const std::string& name, AudioClip clip) {
    clip.name = name;
    clips[name] = std::make_shared<AudioClip>(std::move(clip));
}

Ref<AudioClip> AudioEngine::get(const std::string& name) {
    auto it = clips.find(name);
    return it == clips.end() ? nullptr : it->second;
}

int AudioEngine::play(const std::string& clipName, const AudioPlayOptions& opts) {
    Ref<AudioClip> clip = get(clipName);
    if (!clip) {
        // Fall back to a short synthesized blip so missing assets are audible.
        AudioClip fallback = synthesize("beep", 440, 0.12f, sampleRate);
        addClip(clipName, std::move(fallback));
        clip = get(clipName);
    }
    Voice v;
    v.clip = clip;
    v.volume = opts.volume;
    v.pitch = opts.pitch;
    v.loop = opts.loop;
    v.spatial = opts.spatial;
    v.pos = opts.position;
    v.minD = opts.minDistance;
    v.maxD = opts.maxDistance;
    voices.push_back(v);
    ++voicesPlayed;
    return (int)voices.size() - 1;
}

void AudioEngine::stopAll() { voices.clear(); }

void AudioEngine::setListener(Vec3 pos, Vec3 forward, Vec3 up) {
    listenerPos = pos;
    listenerForward = forward.normalized();
    listenerRight = Vec3::cross(listenerForward, up).normalized();
}

void AudioEngine::mixFrames(int frames, float* out) {
    for (int i = 0; i < frames * 2; ++i) out[i] = 0;

    for (Voice& v : voices) {
        if (!v.alive || !v.clip) continue;
        const AudioClip& c = *v.clip;
        double srcFrames = c.samples.size() / std::max(1, c.channels);

        float gain = v.volume * master;
        float pan = 0;
        if (v.spatial) {
            Vec3 d = v.pos - listenerPos;
            float dist = d.length();
            float atten = clampv(1.0f - (dist - v.minD) / std::max(0.1f, v.maxD - v.minD), 0.f, 1.f);
            gain *= atten * atten;
            if (dist > 1e-4f)
                pan = clampv(Vec3::dot(d / dist, listenerRight), -1.f, 1.f);
        }
        float gl = std::cos((pan + 1) * PI * 0.25f);
        float gr = std::sin((pan + 1) * PI * 0.25f);

        for (int f = 0; f < frames; ++f) {
            if (v.position >= srcFrames) {
                if (v.loop) v.position = std::fmod(v.position, srcFrames);
                else { v.alive = false; break; }
            }
            size_t i0 = (size_t)v.position;
            double frac = v.position - i0;
            auto sampleAt = [&](size_t frame) -> float {
                if (c.channels >= 2) {
                    size_t idx = (frame % (size_t)srcFrames) * c.channels;
                    return (c.samples[idx] + c.samples[idx + 1]) * 0.5f;
                }
                return c.samples[frame % (size_t)srcFrames];
            };
            float s = sampleAt(i0);
            if (i0 + 1 < (size_t)srcFrames) s = lerpf(s, sampleAt(i0 + 1), (float)frac);
            out[f * 2 + 0] += s * gain * gl;
            out[f * 2 + 1] += s * gain * gr;
            v.position += v.pitch;
        }
    }
    // Remove dead voices.
    voices.erase(std::remove_if(voices.begin(), voices.end(),
                                [](const Voice& v) { return !v.alive; }),
                 voices.end());

    // Soft clip.
    for (int i = 0; i < frames * 2; ++i)
        out[i] = std::tanh(out[i]);
}

void AudioEngine::advance(float dt) {
    int frames = std::max(1, (int)std::lround(dt * sampleRate));
    size_t oldSize = recorded.size();
    recorded.resize(oldSize + frames * 2);
    mixFrames(frames, recorded.data() + oldSize);
}

Result<void> AudioEngine::saveWav(const std::string& path, const std::vector<float>& stereo,
                                  int rate) {
    fs::makeDirs(fs::dirName(path));
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return Result<void>::Fail("IO_ERROR", "Cannot write WAV: " + path);

    u32 dataBytes = (u32)(stereo.size() * 2); // 16-bit
    u32 riffSize = 36 + dataBytes;
    auto put32 = [&](u32 v) { f.write((const char*)&v, 4); };
    auto put16 = [&](u16 v) { f.write((const char*)&v, 2); };

    f.write("RIFF", 4); put32(riffSize); f.write("WAVE", 4);
    f.write("fmt ", 4); put32(16); put16(1); put16(2); put32(rate);
    put32(rate * 2 * 2); put16(4); put16(16);
    f.write("data", 4); put32(dataBytes);
    for (float s : stereo) {
        float c = clampv(s, -1.f, 1.f);
        int16_t pcm = (int16_t)std::lround(c * 32767.f);
        f.write((const char*)&pcm, 2);
    }
    return Result<void>::Ok();
}

AudioClip AudioEngine::synthesize(const std::string& kind, float frequency, float duration,
                                  int rate) {
    AudioClip clip;
    clip.sampleRate = rate;
    clip.channels = 1;
    int n = (int)(duration * rate);
    clip.samples.resize(n);

    Rng rng((u64)(frequency * 1000 + duration * 100));
    for (int i = 0; i < n; ++i) {
        float t = (float)i / rate;
        float p = t / duration;
        float s = 0;
        float env = std::min(1.f, t * 40.f) * std::pow(1.f - p, 1.4f);

        if (kind == "jump") {
            float f = frequency * (1 + p * 1.6f);
            s = std::sin(TWO_PI * f * t) * env * 0.5f;
        } else if (kind == "pickup") {
            float f = frequency * (p < .5f ? 1.0f : 1.5f);
            s = std::sin(TWO_PI * f * t) * env * 0.5f;
        } else if (kind == "hit") {
            float noise = (rng.nextFloat() * 2 - 1);
            s = (noise * 0.6f + std::sin(TWO_PI * frequency * (1 - p * .5f) * t) * 0.5f) * env;
        } else if (kind == "hurt") {
            float f = frequency * (1 - p * .6f);
            s = (std::sin(TWO_PI * f * t) * .6f + (rng.nextFloat()*2-1) * .25f) * env;
        } else if (kind == "die") {
            float f = frequency * (1 - p * .85f);
            s = (std::sin(TWO_PI * f * t) * .5f + std::sin(TWO_PI * f * 1.5f * t) * .2f) * env;
        } else if (kind == "win") {
            float notes[3] = {1, 1.25f, 1.5f};
            int ni = std::min(2, (int)(p * 3));
            s = std::sin(TWO_PI * frequency * notes[ni] * t) * env * .5f;
        } else if (kind == "lose") {
            float f = frequency * (1 - p * .7f);
            s = std::sin(TWO_PI * f * t) * env * .5f;
        } else { // beep
            s = std::sin(TWO_PI * frequency * t) * env * .4f;
        }
        clip.samples[i] = s;
    }
    return clip;
}

} // namespace xem
