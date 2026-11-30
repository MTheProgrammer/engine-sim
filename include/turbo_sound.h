#ifndef ATG_ENGINE_SIM_TURBO_SOUND_H
#define ATG_ENGINE_SIM_TURBO_SOUND_H

#include <cstdint>

// Audio-rate synthesis of a turbocharger from its control values (Turbocharger::Control): the compressor whine
// (a tone at the shaft's pitch), the intake whoosh (band-passed noise rising with shaft speed), the blow-off valve's
// vent (a band of hiss), compressor surge (noise chopped at the surge rate) and wastegate hiss. Output is about -1..1.
// No allocation; deterministic for a given seed.
class TurboSound {
    public:
        struct Biquad {
            float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
            float z1 = 0, z2 = 0;

            void bandPass(float frequency, float q, float sampleRate);
            void highPass(float frequency, float q, float sampleRate);
            void lowPass(float frequency, float q, float sampleRate);
            float f(float x) {
                const float y = b0 * x + z1;
                z1 = b1 * x - a1 * y + z2;
                z2 = b2 * x - a2 * y;
                return y;
            }
        };

    public:
        TurboSound();

        void initialize(double whineFrequency, double sampleRate, uint32_t seed);
        float render(const float *controls);

    protected:
        float noise();

        float m_whineFrequency;
        float m_sampleRate;
        uint32_t m_noiseState;

        double m_whinePhase;
        double m_flutterPhase;
        float m_whineWobble;

        int m_retune;  // samples until the whoosh filter follows the shaft again
        Biquad m_whoosh;
        Biquad m_blowOff;
        Biquad m_blowOffHigh;
        Biquad m_flutter;
        Biquad m_wastegate;
        Biquad m_wobble;
};

#endif /* ATG_ENGINE_SIM_TURBO_SOUND_H */
