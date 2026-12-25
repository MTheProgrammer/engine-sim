#ifndef ATG_ENGINE_SIM_ENGINE_SYNTHESIZER_H
#define ATG_ENGINE_SIM_ENGINE_SYNTHESIZER_H

#include "convolution_filter.h"
#include "leveling_filter.h"
#include "derivative_filter.h"
#include "low_pass_filter.h"
#include "jitter_filter.h"
#include "ring_buffer.h"
#include "butterworth_low_pass_filter.h"
#include "turbo_sound.h"
#include "random.h"
#include "engine_noise.h"

#include <array>
#include <cinttypes>
#include <thread>
#include <mutex>
#include <vector>
#include <atomic>
#include <condition_variable>

// Turns the simulation's exhaust signal (one input channel per exhaust system, at the simulation's rate) and its
// turbochargers' controls into audio. The simulation thread writes input (writeInput, endInputBlock); a render
// thread (startAudioRenderingThread, or a host calling renderAudio itself) resamples, filters and convolves it;
// the audio device's thread takes the result (readAudioOutput).
class Synthesizer {
    public:
        struct AudioParameters {
            float volume = 1.0f;
            float convolution = 1.0f;
            float dF_F_mix = 0.01f;
            float inputSampleNoise = 0.5f;
            float inputSampleNoiseFrequencyCutoff = 10000.0f;
            float airNoise = 1.0f;
            float airNoiseFrequencyCutoff = 2000.0f;
            float levelerTarget = 30000.0f;
            float levelerMaxGain = 1.9f;
            float levelerMinGain = 0.00001f;
            float leveling = 0.75f;      // 1: the exhaust is as loud at idle as at full load, 0: as simulated
            float turboMuffling = 1.0f;  // of what a turbine takes from its exhaust's sound (setExhaust)
            float blockVolume = 1.0f;    // combustion noise
            float mechanicalVolume = 1.0f;  // valves, piston slap, the timing drive
            float timingVolume = 1.0f;   // of the timing drive alone, beside mechanicalVolume
            float intakeVolume = 1.0f;
            float pipeVolume = 1.0f;     // of the exhaust pipes' waves, which the impulse response doesn't filter
            // The input low-pass (was a hard-coded 1900 Hz): what passes of the simulated exhaust
            // signal before the impulse response. Applied by writeInput, at most 0.4 x the input sample rate.
            float inputLowPassCutoff = 1900.0f;
        };

        struct Parameters {
            int inputChannelCount = 1;
            int turboCount = 0;  // writeInput() takes this many TurboControls
            int inputBufferSize = 1024;
            int audioBufferSize = 44100;
            float inputSampleRate = 10000;
            float audioSampleRate = 44100;
            AudioParameters initialAudioParameters;
        };

        // Where readAudioOutput() puts what each part of the engine sounds like, for a host that places them apart
        // (the exhaust at the tailpipe, the intake at its mouth, the engine in its bay): mono, all of the same
        // moment. They add up to the mix, but for its limiter. A null one is left out.
        struct AudioSources {
            int16_t *mix = nullptr;
            int16_t *exhaust = nullptr;  // through its muffler, its pipes, the crackle, wastegates
            int16_t *intake = nullptr;   // the air drawn; the turbochargers' whine and blow-off
            int16_t *engine = nullptr;   // the block: combustion and mechanical noise
        };

    public:
        Synthesizer();
        ~Synthesizer();

        void initialize(const Parameters &p);
        void initializeImpulseResponse(
            const int16_t *impulseResponse,
            unsigned int samples,
            float volume,
            int index);
        // The exhaust on an input channel: the peak of its input at full load (what the leveling is measured against;
        // 0: not known), the turbocharger it drives (-1: none) and how much of its sound that takes (1: a usual one).
        void setExhaust(int index, double fullLoadPeak, int turbo = -1, double muffling = 0);
        void initializeEngineNoise(const EngineNoise::Parameters &params);
        void initializeTurbo(int index, double whineFrequency);
        // Seeds the air noise. Not while the audio thread runs.
        void setNoiseSeed(uint32_t seed) { m_noise.setSeed(seed); }
        void startAudioRenderingThread();
        void endAudioRenderingThread();
        void destroy();

        // Takes the next samples, padded with silence; returns how many there were. Either the mix or the sources:
        // both take from the same stream.
        int readAudioOutput(int samples, int16_t *mix);
        int readAudioOutput(int samples, const AudioSources &sources);

        // One simulation step: a sample per input channel, and the controls of each turbocharger (turboCount of
        // them; may be null when there are none). Without `noise` the engine is heard by its exhaust only. `pipes`:
        // what the open end of each exhaust radiates (ExhaustPipes), one per input channel, in the same units.
        void writeInput(
            const double *exhaust,
            const TurboControls *turbos = nullptr,
            const EngineNoiseInput *noise = nullptr,
            const double *pipes = nullptr);
        void endInputBlock();

        void waitProcessed();

        // Renders one block (at most what keeps 2000 samples ahead of the reader). Blocks until there is input
        // that endInputBlock has released; the audio thread's loop, or a host's own.
        void renderAudio();

        double getLatency() const;
        // Input samples written but not yet rendered (for a host that renders on its own thread).
        int pendingInputSamples();

        void setInputSampleRate(double sampleRate);
        double getInputSampleRate() const { return m_inputSampleRate; }

        double getLevelerGain() const { return m_levelerGain; }
        AudioParameters getAudioParameters();
        void setAudioParameters(const AudioParameters &params);

    private:
        // Input at the audio rate: written by writeInput, read (transferBuffer) and rendered by the render thread.
        template <typename T_Input, typename T_Sample>
        struct Channel {
            RingBuffer<T_Sample> data;
            std::vector<T_Sample> transferBuffer;
            T_Input lastInput = T_Input();
        };

        struct ProcessingFilters {
            ConvolutionFilter convolution;
            DerivativeFilter derivative;
            JitterFilter jitterFilter;
            ButterworthLowPassFilter<float> airNoiseLowPass;
            LowPassFilter inputDcFilter;
            ButterworthLowPassFilter<double> antialiasing;
            TurboSound::Biquad turbine;
            TurboSound::Biquad pipeTurbine;
            ButterworthLowPassFilter<double> pipeAntialiasing;
            int turbo = -1;
            float muffling = 0;
            float fullLoadPeak = 0;
            float responseGain = 1;  // of the impulse response, for the exhaust's band
        };

        void updateLeveler();
        void audioRenderingThread();
        // The mix, then the sources in AudioSources' order.
        static constexpr size_t OutputCount = 4;
        using Frame = std::array<int16_t, OutputCount>;
        Frame renderSample(int inputOffset);
        double inputDistance(double s1, double s0) const;

        // Calls write(f) for each audio-rate sample between the previous input sample (f = 0) and this one (f = 1).
        template <typename T_Write>
        void resampleInput(size_t writeIndex, double distance, T_Write &&write) const;

        ButterworthLowPassFilter<float> m_antialiasing;
        LevelingFilter m_levelingFilter;                        // the render thread's
        std::atomic<float> m_levelerGain{1.0f};                 // its gain after the last block, for getLevelerGain
        std::vector<Channel<double, float>> m_inputChannels;
        std::vector<Channel<double, float>> m_pipeChannels;     // as many
        std::vector<Channel<TurboControls, TurboControls>> m_turboChannels;  // resampled like the inputs, unfiltered
        std::vector<TurboSound> m_turboSounds;
        Channel<EngineNoiseInput, EngineNoiseInput> m_noiseChannel;
        EngineNoise m_engineNoise;
        std::vector<ProcessingFilters> m_filters;
        AudioParameters m_audioParameters;   // under m_lock0 (setAudioParameters)
        AudioParameters m_renderParameters;  // the render thread's copy, taken under m_lock0
        int m_inputBufferSize;
        int m_inputSamplesRead;
        std::atomic<int> m_latency{0};
        double m_inputWriteOffset;
        double m_lastInputSampleOffset;

        RingBuffer<Frame> m_audioBuffer;  // under m_lock0
        std::vector<Frame> m_rendered;    // the render thread's, before it goes into m_audioBuffer
        int m_audioBufferSize;

        float m_inputSampleRate;
        float m_audioSampleRate;

        std::thread *m_thread;
        std::atomic<bool> m_run;
        std::atomic<float> m_inputLowPassTarget{1900.0f};  // setAudioParameters -> writeInput
        float m_inputLowPassApplied = 1900.0f;             // writeInput's thread only
        bool m_processed;

        std::mutex m_lock0;  // the input rings, m_inputSamplesRead, m_processed, the audio ring, the parameters
        std::condition_variable m_cv0;

        Random m_noise;  // the render thread's
};

#endif /* ATG_ENGINE_SIM_ENGINE_SYNTHESIZER_H */
