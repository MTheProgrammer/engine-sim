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

#include <cinttypes>
#include <thread>
#include <mutex>
#include <vector>
#include <atomic>
#include <condition_variable>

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
            // The input low-pass (was a hard-coded 1900 Hz): what passes of the simulated exhaust
            // signal before the impulse response. Applied by writeInput, at most 0.4 x the input sample rate.
            float inputLowPassCutoff = 1900.0f;
        };

        struct Parameters {
            int inputChannelCount = 1;
            int turboCount = 0;  // each adds Turbocharger::ControlCount control values to writeInput()'s data
            int inputBufferSize = 1024;
            int audioBufferSize = 44100;
            float inputSampleRate = 10000;
            float audioSampleRate = 44100;
            AudioParameters initialAudioParameters;
        };

        struct InputChannel {
            RingBuffer<float> data;
            float *transferBuffer = nullptr;
            double lastInputSample = 0.0f;
        };

        struct ProcessingFilters {
            ConvolutionFilter convolution;
            DerivativeFilter derivative;
            JitterFilter jitterFilter;
            ButterworthLowPassFilter<float> airNoiseLowPass;
            LowPassFilter inputDcFilter;
            ButterworthLowPassFilter<double> antialiasing;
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
        void initializeTurbo(int index, double whineFrequency);
        // Seeds the air noise. Not while the audio thread runs.
        void setNoiseSeed(uint32_t seed) { m_noise.setSeed(seed); }
        void startAudioRenderingThread();
        void endAudioRenderingThread();
        void destroy();

        int readAudioOutput(int samples, int16_t *buffer);

        void writeInput(const double *data);
        void endInputBlock();

        void waitProcessed();

        void audioRenderingThread();
        void renderAudio();

        double getLatency() const;
        // Input samples written but not yet rendered (for a host that renders on its own thread).
        int pendingInputSamples();

        int inputDelta(int s1, int s0) const;
        double inputDistance(double s1, double s0) const;

        void setInputSampleRate(double sampleRate);
        double getInputSampleRate() const { return m_inputSampleRate; }

        int16_t renderAudio(int inputOffset);

        double getLevelerGain();
        AudioParameters getAudioParameters();
        void setAudioParameters(const AudioParameters &params);

    //protected:
        ButterworthLowPassFilter<float> m_antialiasing;
        LevelingFilter m_levelingFilter;
        InputChannel *m_inputChannels;
        InputChannel *m_controlChannels = nullptr;  // turbo controls, resampled like the inputs but not filtered
        int m_controlChannelCount = 0;
        TurboSound *m_turboSounds = nullptr;
        int m_turboCount = 0;
        AudioParameters m_audioParameters;   // under m_lock0 (setAudioParameters)
        AudioParameters m_renderParameters;  // the render thread's copy, taken under m_lock0
        int m_inputChannelCount;
        int m_inputBufferSize;
        int m_inputSamplesRead;
        std::atomic<int> m_latency{0};
        double m_inputWriteOffset;
        double m_lastInputSampleOffset;

        RingBuffer<int16_t> m_audioBuffer;  // under m_lock0
        std::vector<int16_t> m_rendered;    // the render thread's, before it goes into m_audioBuffer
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

        ProcessingFilters *m_filters;
        Random m_noise;  // the render thread's
};

#endif /* ATG_ENGINE_SIM_ENGINE_SYNTHESIZER_H */
