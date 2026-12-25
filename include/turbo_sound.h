#ifndef ATG_ENGINE_SIM_TURBO_SOUND_H
#define ATG_ENGINE_SIM_TURBO_SOUND_H

#include <cstdint>

// What a turbocharger sounds like at one moment: the simulation publishes one per step (Turbocharger::getControls),
// the synthesizer resamples them to the audio rate and TurboSound renders them.
struct TurboControls {
    float shaftSpeed = 0;   // 0..1 of full shaft speed (the whine's pitch)
    float whine = 0;        // amplitude
    float whoosh = 0;       // amplitude
    float blowOff = 0;      // amplitude
    float flutter = 0;      // amplitude
    float flutterRate = 0;  // Hz
    float wastegate = 0;    // amplitude
    float bypass = 0;       // 0..1, the wastegate's opening: exhaust that passes the turbine by, not muffled by it

    static TurboControls lerp(const TurboControls &a, const TurboControls &b, float f) {
        TurboControls c;
        c.shaftSpeed = a.shaftSpeed + (b.shaftSpeed - a.shaftSpeed) * f;
        c.whine = a.whine + (b.whine - a.whine) * f;
        c.whoosh = a.whoosh + (b.whoosh - a.whoosh) * f;
        c.blowOff = a.blowOff + (b.blowOff - a.blowOff) * f;
        c.flutter = a.flutter + (b.flutter - a.flutter) * f;
        c.flutterRate = a.flutterRate + (b.flutterRate - a.flutterRate) * f;
        c.wastegate = a.wastegate + (b.wastegate - a.wastegate) * f;
        c.bypass = a.bypass + (b.bypass - a.bypass) * f;
        return c;
    }
};

// Audio-rate synthesis of a turbocharger from its controls: the compressor whine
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
        static constexpr double DefaultWhineFrequency = 7000.0;  // at full shaft speed, Hz

        TurboSound();

        void initialize(double whineFrequency, double sampleRate, uint32_t seed);
        // All of it; *wastegate (when given) is the part of it that leaves by the exhaust, not at the compressor.
        float render(const TurboControls &controls, float *wastegate = nullptr);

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
