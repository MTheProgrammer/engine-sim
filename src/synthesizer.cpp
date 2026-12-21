#include "../include/synthesizer.h"

#include "../include/utilities.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>

#undef min
#undef max

namespace {
    // The render thread keeps this many samples ahead of the reader, no more (latency).
    constexpr int kRenderAhead = 2000;

    // Impulse responses are cut after their last sample above this level, and at this length.
    constexpr int kImpulseResponseFloor = 100;
    constexpr unsigned int kImpulseResponseMaxSamples = 10000;

    // With a turbocharger the engine leaves some headroom for it.
    constexpr float kEngineShareWithTurbo = 0.75f;
    constexpr float kTurboShare = 0.35f;
}

Synthesizer::Synthesizer() {
    m_inputBufferSize = 0;
    m_inputWriteOffset = 0.0;
    m_inputSamplesRead = 0;

    m_audioBufferSize = 0;

    m_inputSampleRate = 0.0;
    m_audioSampleRate = 0.0;

    m_lastInputSampleOffset = 0.0;

    m_run = true;
    m_processed = true;
    m_thread = nullptr;
}

Synthesizer::~Synthesizer() {
    assert(m_inputChannels.empty());
    assert(m_thread == nullptr);
    assert(m_filters.empty());
}

void Synthesizer::initialize(const Parameters &p) {
    m_inputBufferSize = p.inputBufferSize;
    m_audioBufferSize = p.audioBufferSize;
    m_inputSampleRate = p.inputSampleRate;
    m_audioSampleRate = p.audioSampleRate;
    m_audioParameters = p.initialAudioParameters;
    m_renderParameters = m_audioParameters;

    m_inputSamplesRead = 0;
    m_inputWriteOffset = 0;
    m_lastInputSampleOffset = 0;
    m_processed = true;
    m_latency = 0;

    m_audioBuffer.initialize(p.audioBufferSize);

    const size_t inputBufferSize = static_cast<size_t>(p.inputBufferSize);
    m_inputChannels = std::vector<Channel<double, float>>(static_cast<size_t>(p.inputChannelCount));
    for (Channel<double, float> &channel : m_inputChannels) {
        channel.transferBuffer.resize(inputBufferSize);
        channel.data.initialize(inputBufferSize);
    }

    const size_t turboCount = static_cast<size_t>(p.turboCount);
    m_turboChannels = std::vector<Channel<TurboControls, TurboControls>>(turboCount);
    for (Channel<TurboControls, TurboControls> &channel : m_turboChannels) {
        channel.transferBuffer.resize(inputBufferSize);
        channel.data.initialize(inputBufferSize);
    }
    m_turboSounds = std::vector<TurboSound>(turboCount);
    for (size_t i = 0; i < turboCount; ++i) {
        m_turboSounds[i].initialize(TurboSound::DefaultWhineFrequency, m_audioSampleRate,
            static_cast<uint32_t>(i + 1));
    }

    m_filters = std::vector<ProcessingFilters>(static_cast<size_t>(p.inputChannelCount));
    for (ProcessingFilters &filters : m_filters) {
        filters.airNoiseLowPass.setCutoffFrequency(
            m_audioParameters.airNoiseFrequencyCutoff, m_audioSampleRate);

        filters.derivative.m_dt = 1 / m_audioSampleRate;

        filters.inputDcFilter.setCutoffFrequency(10.0);
        filters.inputDcFilter.m_dt = 1 / m_audioSampleRate;

        filters.jitterFilter.initialize(
            10,
            m_audioParameters.inputSampleNoiseFrequencyCutoff,
            m_audioSampleRate);

        filters.antialiasing.setCutoffFrequency(m_audioParameters.inputLowPassCutoff, m_audioSampleRate);
    }
    m_inputLowPassTarget = m_audioParameters.inputLowPassCutoff;
    m_inputLowPassApplied = m_audioParameters.inputLowPassCutoff;

    m_levelingFilter.p_target = m_audioParameters.levelerTarget;
    m_levelingFilter.p_maxLevel = m_audioParameters.levelerMaxGain;
    m_levelingFilter.p_minLevel = m_audioParameters.levelerMinGain;
    m_levelerGain = m_levelingFilter.getAttenuation();
    m_antialiasing.setCutoffFrequency(m_audioSampleRate * 0.45f, m_audioSampleRate);
}

void Synthesizer::initializeImpulseResponse(
    const int16_t *impulseResponse,
    unsigned int samples,
    float volume,
    int index)
{
    unsigned int clippedLength = 0;
    for (unsigned int i = 0; i < samples; ++i) {
        if (std::abs(impulseResponse[i]) > kImpulseResponseFloor) {
            clippedLength = i + 1;
        }
    }

    ConvolutionFilter &convolution = m_filters[static_cast<size_t>(index)].convolution;
    const unsigned int sampleCount = std::min(kImpulseResponseMaxSamples, clippedLength);
    convolution.initialize(static_cast<int>(sampleCount));
    for (unsigned int i = 0; i < sampleCount; ++i) {
        convolution.getImpulseResponse()[i] = volume * impulseResponse[i] / INT16_MAX;
    }
    convolution.prepare();  // here, not on the render thread's first sample
}

void Synthesizer::initializeTurbo(int index, double whineFrequency) {
    m_turboSounds[static_cast<size_t>(index)].initialize(
        whineFrequency, m_audioSampleRate, static_cast<uint32_t>(index + 1));
}

void Synthesizer::startAudioRenderingThread() {
    m_run = true;
    m_thread = new std::thread(&Synthesizer::audioRenderingThread, this);
}

void Synthesizer::endAudioRenderingThread() {
    if (m_thread != nullptr) {
        m_run = false;
        endInputBlock();

        m_thread->join();
        delete m_thread;

        m_thread = nullptr;
    }
}

void Synthesizer::destroy() {
    m_audioBuffer.destroy();

    for (ProcessingFilters &filters : m_filters) {
        filters.convolution.destroy();
    }

    m_inputChannels.clear();
    m_turboChannels.clear();
    m_turboSounds.clear();
    m_filters.clear();
}

int Synthesizer::readAudioOutput(int samples, int16_t *buffer) {
    int newDataLength;
    {
        std::lock_guard<std::mutex> lock(m_lock0);

        newDataLength = static_cast<int>(m_audioBuffer.size());
        if (newDataLength >= samples) {
            m_audioBuffer.readAndRemove(static_cast<size_t>(samples), buffer);
        }
        else {
            m_audioBuffer.readAndRemove(static_cast<size_t>(newDataLength), buffer);
            memset(
                buffer + newDataLength,
                0,
                sizeof(int16_t) * (static_cast<size_t>(samples) - static_cast<size_t>(newDataLength)));
        }
    }
    // From danieljsinclair/engine-sim 6bf893e: wake the render thread as the ring drains, not only at
    // endInputBlock, so it refills sooner (fewer underruns).
    m_cv0.notify_one();

    return std::min(samples, newDataLength);
}

void Synthesizer::waitProcessed() {
    std::unique_lock<std::mutex> lk(m_lock0);
    m_cv0.wait(lk, [this] { return m_processed; });
}

template <typename T_Write>
void Synthesizer::resampleInput(size_t writeIndex, double distance, T_Write &&write) const {
    double s = inputDistance(static_cast<double>(writeIndex), m_lastInputSampleOffset);
    for (; s <= distance; s += 1.0) {
        if (s >= m_inputBufferSize) s -= m_inputBufferSize;
        write(s / distance);
    }
}

void Synthesizer::writeInput(const double *exhaust, const TurboControls *turbos) {
    // A new input low-pass cutoff (setAudioParameters) is applied here, on the thread that runs the filter.
    const float lowPass =
        std::min(m_inputLowPassTarget.load(), 0.4f * m_inputSampleRate);
    if (lowPass != m_inputLowPassApplied) {
        for (ProcessingFilters &filters : m_filters) {
            filters.antialiasing.setCutoffFrequency(lowPass, m_audioSampleRate);
        }
        m_inputLowPassApplied = lowPass;
    }

    // The rings are read by the render thread (renderAudio, under m_lock0) while they are written here.
    std::lock_guard<std::mutex> lock(m_lock0);
    m_inputWriteOffset += static_cast<double>(m_audioSampleRate) / static_cast<double>(m_inputSampleRate);
    if (m_inputWriteOffset >= static_cast<double>(m_inputBufferSize)) {
        m_inputWriteOffset -= static_cast<double>(m_inputBufferSize);
    }

    const double distance = inputDistance(m_inputWriteOffset, m_lastInputSampleOffset);
    for (size_t i = 0; i < m_inputChannels.size(); ++i) {
        Channel<double, float> &channel = m_inputChannels[i];
        ButterworthLowPassFilter<double> &antialiasing = m_filters[i].antialiasing;
        const double last = channel.lastInput, next = exhaust[i];
        resampleInput(channel.data.writeIndex(), distance, [&](double f) {
            const double sample = last * (1 - f) + next * f;
            channel.data.write(static_cast<float>(antialiasing.fast_f(static_cast<float>(sample))));
        });

        channel.lastInput = next;
    }

    // Turbo controls: the same resampling, unfiltered.
    for (size_t i = 0; i < m_turboChannels.size(); ++i) {
        Channel<TurboControls, TurboControls> &channel = m_turboChannels[i];
        const TurboControls last = channel.lastInput, next = turbos[i];
        resampleInput(channel.data.writeIndex(), distance, [&](double f) {
            channel.data.write(TurboControls::lerp(last, next, static_cast<float>(f)));
        });

        channel.lastInput = next;
    }

    m_lastInputSampleOffset = m_inputWriteOffset;
}

void Synthesizer::endInputBlock() {
    // The same lock as renderAudio's: both touch the input rings, m_inputSamplesRead and m_processed.
    std::unique_lock<std::mutex> lk(m_lock0);

    const size_t read = static_cast<size_t>(m_inputSamplesRead);
    for (Channel<double, float> &channel : m_inputChannels) {
        channel.data.removeBeginning(read);
    }
    for (Channel<TurboControls, TurboControls> &channel : m_turboChannels) {
        channel.data.removeBeginning(read);
    }

    if (!m_inputChannels.empty()) {
        m_latency = static_cast<int>(m_inputChannels[0].data.size());
    }

    m_inputSamplesRead = 0;
    m_processed = false;

    lk.unlock();
    m_cv0.notify_one();
}

void Synthesizer::audioRenderingThread() {
    while (m_run) {
        renderAudio();
    }
}

void Synthesizer::renderAudio() {
    std::unique_lock<std::mutex> lk0(m_lock0);

    m_cv0.wait(lk0, [this] {
        // Without an input channel (an engine with no exhaust system) there is nothing to render, ever.
        const bool inputAvailable =
            !m_inputChannels.empty()
            && m_inputChannels[0].data.size() > 0
            && static_cast<int>(m_audioBuffer.size()) < kRenderAhead;
        return !m_run || (inputAvailable && !m_processed);
    });

    const int n = m_inputChannels.empty()
        ? 0
        : std::min(
            std::max(0, kRenderAhead - static_cast<int>(m_audioBuffer.size())),
            static_cast<int>(m_inputChannels[0].data.size()));
    const size_t count = static_cast<size_t>(n);

    for (Channel<double, float> &channel : m_inputChannels) {
        channel.data.read(count, channel.transferBuffer.data());
    }
    for (Channel<TurboControls, TurboControls> &channel : m_turboChannels) {
        channel.data.read(count, channel.transferBuffer.data());
    }

    m_inputSamplesRead = n;
    m_processed = true;
    m_renderParameters = m_audioParameters;  // setAudioParameters may change them once the lock is let go

    lk0.unlock();

    for (ProcessingFilters &filters : m_filters) {
        filters.airNoiseLowPass.setCutoffFrequency(m_renderParameters.airNoiseFrequencyCutoff, m_audioSampleRate);
        filters.jitterFilter.setJitterScale(m_renderParameters.inputSampleNoise);
    }

    // Rendered outside the lock, handed over under it: readAudioOutput takes from the same ring.
    m_rendered.resize(count);
    for (int i = 0; i < n; ++i) {
        m_rendered[static_cast<size_t>(i)] = renderSample(i);
    }
    m_levelerGain = m_levelingFilter.getAttenuation();
    {
        std::lock_guard<std::mutex> lock(m_lock0);
        for (int16_t sample : m_rendered) {
            m_audioBuffer.write(sample);
        }
    }

    m_cv0.notify_one();
}

int Synthesizer::pendingInputSamples() {
    std::lock_guard<std::mutex> lock(m_lock0);
    return m_inputChannels.empty() ? 0 : static_cast<int>(m_inputChannels[0].data.size());
}

double Synthesizer::getLatency() const {
    return static_cast<double>(m_latency) / static_cast<double>(m_audioSampleRate);
}

double Synthesizer::inputDistance(double s1, double s0) const {
    return (s1 < s0)
        ? static_cast<double>(m_inputBufferSize) - s0 + s1
        : s1 - s0;
}

void Synthesizer::setInputSampleRate(double sampleRate) {
    const float rate = static_cast<float>(sampleRate);
    if (rate != m_inputSampleRate) {
        std::lock_guard<std::mutex> lock(m_lock0);
        m_inputSampleRate = rate;
    }
}

int16_t Synthesizer::renderSample(int inputOffset) {
    const size_t offset = static_cast<size_t>(inputOffset);
    const float airNoise = m_renderParameters.airNoise;
    const float dF_F_mix = m_renderParameters.dF_F_mix;
    const float convAmount = m_renderParameters.convolution;

    float signal = 0;
    for (size_t i = 0; i < m_inputChannels.size(); ++i) {
        ProcessingFilters &filters = m_filters[i];

        const float f_in = filters.jitterFilter.fast_f(m_inputChannels[i].transferBuffer[offset]);
        const float f_dc = filters.inputDcFilter.fast_f(f_in);
        const float f = f_in - f_dc;
        const float f_p = filters.derivative.f(f_in);

        const float noise = static_cast<float>(m_noise.bipolar());
        const float r = filters.airNoiseLowPass.fast_f(noise);
        const float r_mixed = airNoise * r + (1 - airNoise);

        float v_in =
            f_p * dF_F_mix
            + f * r_mixed * (1 - dF_F_mix);
        if (std::fpclassify(v_in) == FP_SUBNORMAL) {
            v_in = 0;
        }

        // The dry part is delayed by the convolution's latency (kBlock samples on the FFT path), otherwise a
        // partial mix is comb-filtered
        const float wet = filters.convolution.f(v_in);
        signal +=
            convAmount * wet
            + (1 - convAmount) * filters.convolution.getAlignedInput();
    }

    signal = m_antialiasing.fast_f(signal);

    m_levelingFilter.p_target = m_renderParameters.levelerTarget;
    float v_leveled = m_levelingFilter.f(signal) * m_renderParameters.volume;

    // Turbos join after the leveler, so the engine's gain doesn't pump on a whine or a blow-off. Without one the
    // output is unchanged.
    if (!m_turboSounds.empty()) {
        float turbo = 0;
        for (size_t t = 0; t < m_turboSounds.size(); ++t) {
            turbo += m_turboSounds[t].render(m_turboChannels[t].transferBuffer[offset]);
        }
        v_leveled = kEngineShareWithTurbo * v_leveled
            + kTurboShare * turbo * m_renderParameters.levelerTarget * m_renderParameters.volume;
    }

    const long rounded = std::lround(v_leveled);
    return static_cast<int16_t>(std::clamp(rounded, static_cast<long>(INT16_MIN), static_cast<long>(INT16_MAX)));
}

Synthesizer::AudioParameters Synthesizer::getAudioParameters() {
    std::lock_guard<std::mutex> lock(m_lock0);
    return m_audioParameters;
}

void Synthesizer::setAudioParameters(const AudioParameters &params) {
    std::lock_guard<std::mutex> lock(m_lock0);
    m_audioParameters = params;
    m_inputLowPassTarget = params.inputLowPassCutoff;
}
