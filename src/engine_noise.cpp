#include "../include/engine_noise.h"

#include <algorithm>
#include <cmath>

namespace {
    // The block's main ringing for a half-litre cylinder (Hz), the other modes relative to it, their weights, and the
    // sharpness of all of them. Bandwidth above the simulation's own is only the resampling's images: cut.
    constexpr double kBlockFrequency = 1500.0;
    constexpr double kBlockModes[EngineNoise::BlockModes] = { 0.42, 0.63, 0.81, 1.0, 1.37, 1.79 };
    constexpr float kBlockWeights[EngineNoise::BlockModes] = { 0.8f, 1.0f, 0.9f, 0.8f, 0.6f, 0.4f };
    constexpr float kBlockQ = 5.0f;
    constexpr float kBlockLowPass = 4500.0f;

    // A pipe open at its mouth, closed by the valves: quarter-wave resonances, the odd multiples of the first.
    constexpr double kSpeedOfSound = 343.0;
    constexpr double kPipeModes[3] = { 1.0, 3.0, 5.0 };
    constexpr float kPipeWeights[3] = { 1.0f, 0.6f, 0.35f };
    constexpr float kPipeQ = 0.9f;
    constexpr double kMinPipeFrequency = 70.0, kMaxPipeFrequency = 350.0;

    // The band of the rushing air (Hz).
    constexpr float kRushFrequency = 900.0f;

    // Levels: output per unit of input. Above the knees (in the inputs' units) the inputs are compressed: the block
    // yields little more to a harder knock.
    constexpr float kBlockGain = 0.025f;
    constexpr float kBlockKnee = 20.0f;
    constexpr float kIntakeGain = 0.8f;
    constexpr float kIntakeKnee = 1.0f;
    constexpr float kRushGain = 0.05f;

    float compress(float x, float knee) {
        return knee * std::asinh(x / knee);
    }
}

EngineNoise::EngineNoise() {
    initialize(Parameters(), 44100.0, 1);
}

void EngineNoise::initialize(const Parameters &params, double sampleRate, uint32_t seed) {
    m_noiseState = seed != 0 ? seed : 1;

    // A larger engine is louder, but not in proportion.
    m_flowScale = static_cast<float>(std::sqrt(2.0E-3 / std::max(params.displacement, 1E-5)));

    const float rate = static_cast<float>(sampleRate);
    const double block = kBlockFrequency * std::cbrt(0.5E-3 / std::max(params.cylinderVolume, 1E-5));
    const double pipe = std::clamp(
        kSpeedOfSound / (4.0 * std::max(params.intakeLength, 0.05)), kMinPipeFrequency, kMaxPipeFrequency);
    for (int i = 0; i < BlockModes; ++i) {
        m_block[i] = TurboSound::Biquad();
        m_block[i].bandPass(static_cast<float>(block * kBlockModes[i]), kBlockQ, rate);
    }
    for (int i = 0; i < 3; ++i) {
        m_pipe[i] = TurboSound::Biquad();
        m_pipe[i].bandPass(static_cast<float>(pipe * kPipeModes[i]), kPipeQ, rate);
    }

    m_blockLowPass = TurboSound::Biquad();
    m_blockLowPass.lowPass(kBlockLowPass, 0.7f, rate);
    m_rush = TurboSound::Biquad();
    m_rush.bandPass(kRushFrequency, 0.5f, rate);
}

float EngineNoise::noise() {
    // xorshift32, -1..1
    m_noiseState ^= m_noiseState << 13;
    m_noiseState ^= m_noiseState >> 17;
    m_noiseState ^= m_noiseState << 5;
    return static_cast<float>(m_noiseState) * (2.0f / 4294967295.0f) - 1.0f;
}

EngineNoise::Output EngineNoise::render(const EngineNoiseInput &input) {
    Output output;

    const float knock = m_blockLowPass.f(compress(input.knock, kBlockKnee));
    const float induction = compress(input.induction * m_flowScale, kIntakeKnee);
    float pipe = 0;
    for (int i = 0; i < BlockModes; ++i) {
        output.block += kBlockWeights[i] * m_block[i].f(knock);
    }
    for (int i = 0; i < 3; ++i) {
        pipe += kPipeWeights[i] * m_pipe[i].f(induction);
    }
    output.block *= kBlockGain;

    output.intake = kIntakeGain * pipe + kRushGain * std::fabs(input.airFlow) * m_flowScale * m_rush.f(noise());
    return output;
}
