#ifndef ATG_ENGINE_SIM_ENGINE_NOISE_H
#define ATG_ENGINE_SIM_ENGINE_NOISE_H

#include "turbo_sound.h"

#include <cstdint>
#include <vector>

// What makes the engine itself sound at one moment, beside its exhaust: the simulation publishes one per step, the
// synthesizer resamples them to the audio rate and EngineNoise renders them.
struct EngineNoiseInput {
    // The places where cylinders strike the block: each sounds different. Cylinder i strikes at i % Places.
    static constexpr int Places = 4;

    float knock[Places] = {};  // rate of change of the gas pressure on the pistons there (bar/ms)
    float induction = 0; // rate of change of the air flow into the intakes (mol/s per ms)
    float airFlow = 0;   // that air flow (mol/s)

    static EngineNoiseInput lerp(const EngineNoiseInput &a, const EngineNoiseInput &b, float f) {
        EngineNoiseInput c;
        for (int i = 0; i < Places; ++i) c.knock[i] = a.knock[i] + (b.knock[i] - a.knock[i]) * f;
        c.induction = a.induction + (b.induction - a.induction) * f;
        c.airFlow = a.airFlow + (b.airFlow - a.airFlow) * f;
        return c;
    }
};

// Audio-rate synthesis of two sounds of the engine:
//   - combustion noise: the pressure rise in the cylinders rings the block. Smooth in a petrol engine; in a diesel
//     the fuel that gathered during the ignition delay burns at once, which is its clatter. The block has many
//     damped modes, no clear note; how much of each a cylinder excites depends on its place, and the harder the
//     burn, the more of it is turbulence, different every time.
//   - induction: the pulses of air drawn at the mouth of the intake, through the resonances of its pipe, and the
//     rush of the air. A mouth radiates in proportion to the change of its flow.
// Neither is levelled: their loudness is the simulation's. About -1..1 at full load. No allocation in render(); deterministic
// for a given seed.
class EngineNoise {
    public:
        static constexpr int BlockModes = 28;
        static constexpr int BayReflections = 4;

        struct Parameters {
            double cylinderVolume = 0.5E-3;  // m^3, displaced by one cylinder: larger blocks ring lower
            double displacement = 2.0E-3;    // m^3, of the engine: what its air flow is measured against
            double intakeLength = 0.4;       // m, from the valves to the mouth
        };

        struct Output {
            float block = 0;
            float intake = 0;
        };

    public:
        EngineNoise();

        void initialize(const Parameters &params, double sampleRate, uint32_t seed);
        Output render(const EngineNoiseInput &input);

    protected:
        float noise();

        uint32_t m_noiseState;
        float m_flowScale;

        TurboSound::Biquad m_block[BlockModes];
        float m_blockWeights[BlockModes][EngineNoiseInput::Places];
        float m_turbulence[EngineNoiseInput::Places];  // its envelope, in the knock's units
        float m_turbulenceRise, m_turbulenceDecay;  // per sample
        TurboSound::Biquad m_blockLowPass[EngineNoiseInput::Places];
        struct Reflection {
            std::vector<float> line;
            size_t at = 0;
        };
        Reflection m_bay[BayReflections];  // the engine bay's: all-pass, in series

        TurboSound::Biquad m_pipe[3];
        TurboSound::Biquad m_rush;
};

#endif /* ATG_ENGINE_SIM_ENGINE_NOISE_H */
