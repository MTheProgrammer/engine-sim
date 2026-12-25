#ifndef ATG_ENGINE_SIM_ENGINE_NOISE_H
#define ATG_ENGINE_SIM_ENGINE_NOISE_H

#include "random.h"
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

    // The impacts of this step, at the same places; 1: a hard one. Their loudness does not depend on the step's length.
    float valves[Places] = {};   // valves meeting their seats
    float pistons[Places] = {};  // pistons crossing from one side of the cylinder to the other
    float speed = 0;             // of the crankshaft, revolutions per second

    static EngineNoiseInput lerp(const EngineNoiseInput &a, const EngineNoiseInput &b, float f) {
        EngineNoiseInput c;
        for (int i = 0; i < Places; ++i) c.knock[i] = a.knock[i] + (b.knock[i] - a.knock[i]) * f;
        for (int i = 0; i < Places; ++i) c.valves[i] = a.valves[i] + (b.valves[i] - a.valves[i]) * f;
        for (int i = 0; i < Places; ++i) c.pistons[i] = a.pistons[i] + (b.pistons[i] - a.pistons[i]) * f;
        c.speed = a.speed + (b.speed - a.speed) * f;
        c.induction = a.induction + (b.induction - a.induction) * f;
        c.airFlow = a.airFlow + (b.airFlow - a.airFlow) * f;
        return c;
    }
};

// Audio-rate synthesis of three sounds of the engine:
//   - combustion noise: the pressure rise in the cylinders rings the block. Smooth in a petrol engine; in a diesel
//     the fuel that gathered during the ignition delay burns at once, which is its clatter. The block has many
//     damped modes, no clear note; how much of each a cylinder excites depends on its place, and the harder the
//     burn, the more of it is turbulence, different every time.
//   - induction: the pulses of air drawn at the mouth of the intake, through the resonances of its pipe, and the
//     rush of the air. A mouth radiates in proportion to the change of its flow.
//   - mechanical noise: valves meeting their seats, pistons slapping as the gas pushes them to the cylinder's other
//     side, and the timing drive, whose every tooth meshes a little differently: a tone at its teeth times the
//     crankshaft's speed. All ring the same metal, the light valves its higher modes.
// None is levelled: their loudness is the simulation's. About -1..1 at full load. No allocation in render(); deterministic
// for a given seed.
class EngineNoise {
    public:
        static constexpr int BlockModes = 28;
        static constexpr int BayReflections = 4;
        static constexpr int MechanicalModes = 16;
        static constexpr int DefaultTimingTeeth = 21, MostTimingTeeth = 200;

        struct Parameters {
            double cylinderVolume = 0.5E-3;  // m^3, displaced by one cylinder: larger blocks ring lower
            double displacement = 2.0E-3;    // m^3, of the engine: what its air flow is measured against
            double intakeLength = 0.4;       // m, from the valves to the mouth
            int timingTeeth = DefaultTimingTeeth;  // of the crankshaft's sprocket or gear; clamped to 1..MostTimingTeeth
        };

        struct Output {
            float block = 0;
            float intake = 0;
            float mechanical = 0;
        };

    public:
        EngineNoise();

        void initialize(const Parameters &params, double sampleRate, uint32_t seed);
        // timingVolume: of the timing drive alone, within the mechanical noise.
        Output render(const EngineNoiseInput &input, float timingVolume = 1.0f);

    protected:
        float noise();

        uint32_t m_noiseState;
        float m_flowScale;

        TurboSound::Biquad m_block[BlockModes];
        float m_blockWeights[BlockModes][EngineNoiseInput::Places];
        float m_turbulence[EngineNoiseInput::Places];  // its envelope, in the knock's units
        float m_turbulenceRise, m_turbulenceDecay;  // per sample
        TurboSound::Biquad m_blockLowPass[EngineNoiseInput::Places];
        // The engine bay's reflections: all-pass, in series.
        class Bay {
            public:
                void initialize(double sampleRate);
                float f(float direct);  // with its reflections

            protected:
                struct Reflection {
                    std::vector<float> line;
                    size_t at = 0;
                };
                Reflection m_reflections[BayReflections];
        };
        Bay m_blockBay, m_mechanicalBay;

        float renderMechanical(const EngineNoiseInput &input, float timingVolume);

        Random m_mechanicalNoise;  // its own: the other sounds don't change with it
        TurboSound::Biquad m_mechanical[MechanicalModes];
        float m_valveWeights[MechanicalModes][EngineNoiseInput::Places];
        float m_pistonWeights[MechanicalModes][EngineNoiseInput::Places];
        float m_timingWeights[MechanicalModes];
        int m_timingTeeth = DefaultTimingTeeth;
        float m_toothStrength[MostTimingTeeth];
        double m_revolution = 0;  // of the crankshaft, 0..1
        double m_sampleRate = 44100;

        TurboSound::Biquad m_pipe[3];
        TurboSound::Biquad m_rush;
};

#endif /* ATG_ENGINE_SIM_ENGINE_NOISE_H */
