// Mono PCM16 .wav reading and writing for the tools (the renderer's impulse responses and output, the tests' demo
// files). Header-only.
#ifndef ENGINE_SIM_TOOLS_WAV_H
#define ENGINE_SIM_TOOLS_WAV_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace wav {

// The first channel of a PCM16 file.
inline bool read(const std::string &path, std::vector<int16_t> *out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::vector<unsigned char> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "WAVE", 4) != 0) {
        return false;
    }
    auto u16 = [&](size_t o) { return static_cast<unsigned>(d[o] | d[o + 1] << 8); };
    auto u32 = [&](size_t o) { return u16(o) | u16(o + 2) << 16; };
    unsigned channels = 0, bits = 0;
    for (size_t o = 12; o + 8 <= d.size();) {
        const size_t size = u32(o + 4);
        if (std::memcmp(&d[o], "fmt ", 4) == 0 && o + 24 <= d.size()) {
            channels = u16(o + 10);
            bits = u16(o + 22);
        }
        else if (std::memcmp(&d[o], "data", 4) == 0) {
            if (channels == 0 || bits != 16) return false;
            const size_t frames = std::min(size, d.size() - o - 8) / (2 * channels);
            out->resize(frames);
            for (size_t i = 0; i < frames; ++i) {
                (*out)[i] = static_cast<int16_t>(u16(o + 8 + i * 2 * channels));
            }
            return true;
        }
        o += 8 + size + (size & 1);
    }
    return false;
}

inline bool write(const std::string &path, const std::vector<int16_t> &samples, int rate) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    auto w32 = [&](uint32_t v) {
        const char b[4] = {static_cast<char>(v), static_cast<char>(v >> 8), static_cast<char>(v >> 16),
            static_cast<char>(v >> 24)};
        f.write(b, 4);
    };
    auto w16 = [&](uint16_t v) {
        const char b[2] = {static_cast<char>(v), static_cast<char>(v >> 8)};
        f.write(b, 2);
    };
    const auto bytes = static_cast<uint32_t>(samples.size() * 2);
    f.write("RIFF", 4); w32(36 + bytes); f.write("WAVE", 4);
    f.write("fmt ", 4); w32(16); w16(1); w16(1); w32(static_cast<uint32_t>(rate));
    w32(static_cast<uint32_t>(rate * 2)); w16(2); w16(16);
    f.write("data", 4); w32(bytes);
    for (int16_t s : samples) w16(static_cast<uint16_t>(s));
    return static_cast<bool>(f);
}

// Float samples (-1..1, clamped), `scale` at full level.
inline bool write(const std::string &path, const std::vector<float> &samples, int rate, float scale = 32000.0f) {
    std::vector<int16_t> pcm(samples.size());
    for (size_t i = 0; i < samples.size(); ++i) {
        pcm[i] = static_cast<int16_t>(std::lround(std::clamp(samples[i], -1.0f, 1.0f) * scale));
    }
    return write(path, pcm, rate);
}

}  // namespace wav

#endif /* ENGINE_SIM_TOOLS_WAV_H */
