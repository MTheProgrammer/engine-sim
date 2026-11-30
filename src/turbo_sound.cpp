#include "../include/turbo_sound.h"

#include "../include/turbocharger.h"

#include <algorithm>
#include <cmath>

namespace {
    constexpr double kTwoPi = 6.283185307179586;

    struct Rbj {
        float cosw, alpha, a0;
        Rbj(float frequency, float q, float sampleRate) {
            const float w = static_cast<float>(kTwoPi) * std::min(frequency, 0.45f * sampleRate) / sampleRate;
            cosw = std::cos(w);
            alpha = std::sin(w) / (2.0f * q);
            a0 = 1.0f + alpha;
        }
    };
}

void TurboSound::Biquad::bandPass(float frequency, float q, float sampleRate) {
    const Rbj r(frequency, q, sampleRate);
    b0 = r.alpha / r.a0;
    b1 = 0;
    b2 = -r.alpha / r.a0;
    a1 = -2.0f * r.cosw / r.a0;
    a2 = (1.0f - r.alpha) / r.a0;
}

void TurboSound::Biquad::highPass(float frequency, float q, float sampleRate) {
    const Rbj r(frequency, q, sampleRate);
    b0 = (1.0f + r.cosw) / 2.0f / r.a0;
    b1 = -(1.0f + r.cosw) / r.a0;
    b2 = b0;
    a1 = -2.0f * r.cosw / r.a0;
    a2 = (1.0f - r.alpha) / r.a0;
}

void TurboSound::Biquad::lowPass(float frequency, float q, float sampleRate) {
    const Rbj r(frequency, q, sampleRate);
    b0 = (1.0f - r.cosw) / 2.0f / r.a0;
    b1 = (1.0f - r.cosw) / r.a0;
    b2 = b0;
    a1 = -2.0f * r.cosw / r.a0;
    a2 = (1.0f - r.alpha) / r.a0;
}

TurboSound::TurboSound() {
    m_whineFrequency = 7000.0f;
    m_sampleRate = 44100.0f;
    m_noiseState = 1;
    m_whinePhase = m_flutterPhase = 0;
    m_whineWobble = 0;
    m_retune = 0;
}

void TurboSound::initialize(double whineFrequency, double sampleRate, uint32_t seed) {
    m_whineFrequency = static_cast<float>(whineFrequency);
    m_sampleRate = static_cast<float>(sampleRate);
    m_noiseState = seed != 0 ? seed : 1;
    m_whinePhase = m_flutterPhase = 0;
    m_retune = 0;

    m_whoosh.bandPass(800.0f, 0.7f, m_sampleRate);
    m_blowOff.bandPass(2600.0f, 0.9f, m_sampleRate);
    m_blowOffHigh.highPass(900.0f, 0.7f, m_sampleRate);
    m_flutter.lowPass(900.0f, 0.8f, m_sampleRate);
    m_wastegate.highPass(4000.0f, 0.7f, m_sampleRate);
    m_wobble.lowPass(6.0f, 0.7f, m_sampleRate);
}

float TurboSound::noise() {
    // xorshift32, -1..1
    m_noiseState ^= m_noiseState << 13;
    m_noiseState ^= m_noiseState >> 17;
    m_noiseState ^= m_noiseState << 5;
    return static_cast<float>(m_noiseState) * (2.0f / 4294967295.0f) - 1.0f;
}

float TurboSound::render(const float *c) {
    const float shaft = std::clamp(c[Turbocharger::ShaftSpeed], 0.0f, 1.2f);

    // Whine: the compressor's tone and its octave, with a slow wander in level as the flow is never quite steady.
    m_whineWobble = m_wobble.f(noise());
    const double frequency = static_cast<double>(m_whineFrequency * shaft);
    m_whinePhase += frequency / static_cast<double>(m_sampleRate);
    m_whinePhase -= std::floor(m_whinePhase);
    const float phase = static_cast<float>(kTwoPi * m_whinePhase);
    const float whine = (std::sin(phase) + 0.3f * std::sin(2.0f * phase))
        * (1.0f + 8.0f * m_whineWobble) * 0.2f * std::max(c[Turbocharger::Whine], 0.0f);

    // Whoosh: inlet turbulence, its band rising with shaft speed (retuned every 32 samples).
    if (--m_retune <= 0) {
        m_whoosh.bandPass(500.0f + 2500.0f * shaft, 0.6f, m_sampleRate);
        m_retune = 32;
    }
    const float n = noise();
    const float whoosh = m_whoosh.f(n) * 0.5f * std::max(c[Turbocharger::Whoosh], 0.0f);

    // Blow-off: a band of hiss as the charge vents.
    const float blowOff = m_blowOffHigh.f(m_blowOff.f(n)) * 1.2f * std::max(c[Turbocharger::BlowOff], 0.0f);

    // Flutter: the compressor surging, noise chopped at the surge rate.
    m_flutterPhase += static_cast<double>(std::max(c[Turbocharger::FlutterRate], 1.0f))
        / static_cast<double>(m_sampleRate);
    m_flutterPhase -= std::floor(m_flutterPhase);
    const float pulse = std::max(0.0f, std::sin(static_cast<float>(kTwoPi * m_flutterPhase)));
    const float flutter = m_flutter.f(n) * pulse * pulse * pulse * 1.5f * std::max(c[Turbocharger::Flutter], 0.0f);

    // Wastegate: high hiss while it bypasses exhaust.
    const float wastegate = m_wastegate.f(n) * 0.4f * std::max(c[Turbocharger::Wastegate], 0.0f);

    return whine + whoosh + blowOff + flutter + wastegate;
}
