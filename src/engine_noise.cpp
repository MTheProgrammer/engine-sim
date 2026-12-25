#include "../include/engine_noise.h"

#include "../include/constants.h"

#include <algorithm>
#include <cmath>

namespace {
    // The block's loudest ringing for a half-litre cylinder (Hz); its modes lie from the lowest to the highest,
    // relative to it, at uneven distances, and are weaker the further from it (by this power). They are damped, each
    // by its own measure. Bandwidth above the simulation's own is only the resampling's images: cut.
    constexpr double kBlockFrequency = 1300.0;
    constexpr double kLowestMode = 0.3, kHighestMode = 3.6;
    constexpr double kModeFalloff = 1.1;
    constexpr float kLeastQ = 2.0f, kMostQ = 6.0f;
    constexpr float kBlockLowPass = 4500.0f;

    // The turbulence of a burn: how long it takes to rise and to die away (s), its strength beside the pressure's own, and above which knock
    // (bar/ms) it shows: not in a petrol engine.
    constexpr double kTurbulenceRise = 0.6E-3, kTurbulenceTime = 4.0E-3;
    constexpr float kTurbulence = 1.2f;
    constexpr float kTurbulenceKnee = 6.0f;

    // The engine bay scatters the block's sound: the travel times between its walls (s), how much each returns, and the
    // share of the scattered sound.
    constexpr double kBayTimes[EngineNoise::BayReflections] = { 1.3E-3, 2.9E-3, 4.7E-3, 7.9E-3 };
    constexpr float kBayReturn = 0.55f;
    constexpr float kBayShare = 0.6f;

    // Mechanical noise: its modes, relative to the block's loudest, and their damping. Pistons ring the lower ones,
    // valves the higher; each kind weaker the further from its own (by this power).
    constexpr double kLowestMechanicalMode = 0.5, kHighestMechanicalMode = 5.5;
    constexpr float kLeastMechanicalQ = 2.5f, kMostMechanicalQ = 9.0f;
    constexpr double kPistonMode = 0.9, kValveMode = 3.0, kTimingMode = 1.6;
    constexpr double kMechanicalFalloff = 1.3;

    // Levels: output per unit of input. The timing drive's grows with the engine's speed: this much at the reference
    // speed (revolutions per second), by this power.
    constexpr float kValveGain = 2.5f;
    constexpr float kPistonGain = 2.5f;
    constexpr float kTimingGain = 0.02f;  // a chain's: barely heard. Louder, its clean tone passes for a turbocharger
    constexpr float kTimingReference = 50.0f;
    constexpr float kTimingPower = 1.5f;
    constexpr float kTimingRoughness = 0.6f;  // the share of noise in the meshing of a tooth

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
    constexpr float kBlockGain = 0.0185f;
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
        const double place = (i + 0.5 + 0.45 * noise()) / BlockModes;
        const double mode = kLowestMode * std::pow(kHighestMode / kLowestMode, place);
        const float q = kLeastQ + (kMostQ - kLeastQ) * 0.5f * (1 + noise());
        m_block[i] = TurboSound::Biquad();
        m_block[i].bandPass(static_cast<float>(std::min(block * mode, 0.45 * sampleRate)), q, rate);

        const double strength = std::pow(std::min(mode, 1 / mode), kModeFalloff);
        for (float &weight : m_blockWeights[i]) weight = static_cast<float>(strength) * 1.7f * noise();
    }

    for (int i = 0; i < EngineNoiseInput::Places; ++i) {
        m_turbulence[i] = 0;
        m_blockLowPass[i] = TurboSound::Biquad();
        m_blockLowPass[i].lowPass(kBlockLowPass, 0.7f, rate);
    }
    m_blockBay.initialize(sampleRate);
    m_mechanicalBay.initialize(sampleRate);

    m_turbulenceRise = static_cast<float>(1 - std::exp(-1.0 / (kTurbulenceRise * sampleRate)));
    m_turbulenceDecay = static_cast<float>(1 - std::exp(-1.0 / (kTurbulenceTime * sampleRate)));
    for (int i = 0; i < 3; ++i) {
        m_pipe[i] = TurboSound::Biquad();
        m_pipe[i].bandPass(static_cast<float>(pipe * kPipeModes[i]), kPipeQ, rate);
    }

    m_rush = TurboSound::Biquad();
    m_rush.bandPass(kRushFrequency, 0.5f, rate);

    m_sampleRate = sampleRate;
    m_revolution = 0;

    // The teeth have a generator of their own: their number doesn't change the metal. (The metal's skips the draws
    // that were once the teeth's, which keeps the engines' sound as it was.)
    m_timingTeeth = std::clamp(params.timingTeeth, 1, MostTimingTeeth);
    Random teeth(seed + 1000);
    for (int i = 0; i < m_timingTeeth; ++i) m_toothStrength[i] = static_cast<float>(1.0 + 0.5 * teeth.bipolar());
    m_mechanicalNoise.setSeed(seed + 1000);
    for (int i = 0; i < DefaultTimingTeeth; ++i) m_mechanicalNoise.next();
    for (int i = 0; i < MechanicalModes; ++i) {
        const double place = (i + 0.5 + 0.45 * m_mechanicalNoise.bipolar()) / MechanicalModes;
        const double mode = kLowestMechanicalMode * std::pow(kHighestMechanicalMode / kLowestMechanicalMode, place);
        const float q = kLeastMechanicalQ
            + (kMostMechanicalQ - kLeastMechanicalQ) * static_cast<float>(m_mechanicalNoise.uniform());
        m_mechanical[i] = TurboSound::Biquad();
        m_mechanical[i].bandPass(static_cast<float>(std::min(block * mode, 0.45 * sampleRate)), q, rate);

        const auto weight = [&](double own) {
            const double strength = std::pow(std::min(mode / own, own / mode), kMechanicalFalloff);
            return static_cast<float>(strength * 1.7 * m_mechanicalNoise.bipolar());
        };
        for (float &w : m_valveWeights[i]) w = weight(kValveMode);
        for (float &w : m_pistonWeights[i]) w = weight(kPistonMode);
        m_timingWeights[i] = weight(kTimingMode);
    }
}

void EngineNoise::Bay::initialize(double sampleRate) {
    for (int i = 0; i < BayReflections; ++i) {
        m_reflections[i].line.assign(static_cast<size_t>(kBayTimes[i] * sampleRate) + 1, 0.0f);
        m_reflections[i].at = 0;
    }
}

float EngineNoise::Bay::f(float direct) {
    float scattered = direct;
    for (Reflection &r : m_reflections) {
        const float late = r.line[r.at], in = scattered + kBayReturn * late;
        r.line[r.at] = in;
        r.at = (r.at + 1) % r.line.size();
        scattered = late - kBayReturn * in;
    }
    return (1 - kBayShare) * direct + kBayShare * scattered;
}

float EngineNoise::noise() {
    // xorshift32, -1..1
    m_noiseState ^= m_noiseState << 13;
    m_noiseState ^= m_noiseState >> 17;
    m_noiseState ^= m_noiseState << 5;
    return static_cast<float>(m_noiseState) * (2.0f / 4294967295.0f) - 1.0f;
}

EngineNoise::Output EngineNoise::render(const EngineNoiseInput &input, float timingVolume) {
    Output output;

    float strikes[EngineNoiseInput::Places];
    for (int i = 0; i < EngineNoiseInput::Places; ++i) {
        const float knock = compress(input.knock[i], kBlockKnee);
        const float burn = std::max(knock, 0.0f);  // not the expansion
        const float turbulence = burn * burn / (burn + kTurbulenceKnee);
        m_turbulence[i] += (turbulence > m_turbulence[i] ? m_turbulenceRise : m_turbulenceDecay)
            * (turbulence - m_turbulence[i]);
        strikes[i] = m_blockLowPass[i].f(knock + kTurbulence * m_turbulence[i] * noise());
    }

    const float induction = compress(input.induction * m_flowScale, kIntakeKnee);
    float pipe = 0;
    for (int i = 0; i < BlockModes; ++i) {
        float strike = 0;
        for (int j = 0; j < EngineNoiseInput::Places; ++j) strike += m_blockWeights[i][j] * strikes[j];
        output.block += m_block[i].f(strike);
    }
    for (int i = 0; i < 3; ++i) {
        pipe += kPipeWeights[i] * m_pipe[i].f(induction);
    }

    output.block = kBlockGain * m_blockBay.f(output.block);
    output.mechanical = renderMechanical(input, timingVolume);

    output.intake = kIntakeGain * pipe + kRushGain * std::fabs(input.airFlow) * m_flowScale * m_rush.f(noise());
    return output;
}

float EngineNoise::renderMechanical(const EngineNoiseInput &input, float timingVolume) {
    // The timing drive: a push from each tooth as it meshes.
    const float speed = std::fabs(input.speed);
    m_revolution += speed / m_sampleRate;
    m_revolution -= std::floor(m_revolution);
    const double teeth = m_revolution * m_timingTeeth;
    const int tooth = std::min(static_cast<int>(teeth), m_timingTeeth - 1);
    const float push = std::sin(static_cast<float>(constants::pi * (teeth - tooth)));
    const float rough = 1 + kTimingRoughness * static_cast<float>(m_mechanicalNoise.bipolar());
    const float timing = timingVolume * kTimingGain * std::pow(speed / kTimingReference, kTimingPower)
        * m_toothStrength[tooth] * rough * push * push * push;

    float sum = 0;
    for (int i = 0; i < MechanicalModes; ++i) {
        float strike = m_timingWeights[i] * timing;
        for (int j = 0; j < EngineNoiseInput::Places; ++j) {
            strike += m_valveWeights[i][j] * kValveGain * input.valves[j]
                + m_pistonWeights[i][j] * kPistonGain * input.pistons[j];
        }
        sum += m_mechanical[i].f(strike);
    }
    return m_mechanicalBay.f(sum);
}
