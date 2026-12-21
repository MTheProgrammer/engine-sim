#include "../include/synthesizer.h"

#include "../include/turbocharger.h"
#include "../include/utilities.h"

#include <algorithm>
#include <cassert>
#include <cmath>

#undef min
#undef max

Synthesizer::Synthesizer() {
    m_inputChannels = nullptr;
    m_inputChannelCount = 0;
    m_inputBufferSize = 0;
    m_inputWriteOffset = 0.0;
    m_inputSamplesRead = 0;

    m_audioBufferSize = 0;

    m_inputSampleRate = 0.0;
    m_audioSampleRate = 0.0;

    m_lastInputSampleOffset = 0.0;

    m_run = true;
    m_thread = nullptr;
    m_filters = nullptr;
}

Synthesizer::~Synthesizer() {
    assert(m_inputChannels == nullptr);
    assert(m_thread == nullptr);
    assert(m_filters == nullptr);
}

void Synthesizer::initialize(const Parameters &p) {
    m_inputChannelCount = p.inputChannelCount;
    m_inputBufferSize = p.inputBufferSize;
    m_inputWriteOffset = p.inputBufferSize;
    m_audioBufferSize = p.audioBufferSize;
    m_inputSampleRate = p.inputSampleRate;
    m_audioSampleRate = p.audioSampleRate;
    m_audioParameters = p.initialAudioParameters;
    m_renderParameters = m_audioParameters;

    m_inputSamplesRead = 0;

    m_inputWriteOffset = 0;
    m_processed = true;

    m_audioBuffer.initialize(p.audioBufferSize);
    m_inputChannels = new InputChannel[p.inputChannelCount];
    for (int i = 0; i < p.inputChannelCount; ++i) {
        m_inputChannels[i].transferBuffer = new float[p.inputBufferSize];
        m_inputChannels[i].data.initialize(p.inputBufferSize);
    }

    m_turboCount = p.turboCount;
    m_controlChannelCount = p.turboCount * Turbocharger::ControlCount;
    if (m_controlChannelCount > 0) {
        m_controlChannels = new InputChannel[m_controlChannelCount];
        for (int i = 0; i < m_controlChannelCount; ++i) {
            m_controlChannels[i].transferBuffer = new float[p.inputBufferSize];
            m_controlChannels[i].data.initialize(p.inputBufferSize);
        }
        m_turboSounds = new TurboSound[m_turboCount];
        for (int i = 0; i < m_turboCount; ++i) {
            m_turboSounds[i].initialize(Turbocharger::Parameters().whineFrequency, m_audioSampleRate,
                static_cast<uint32_t>(i + 1));
        }
    }

    m_filters = new ProcessingFilters[p.inputChannelCount];
    for (int i = 0; i < p.inputChannelCount; ++i) {
        m_filters[i].airNoiseLowPass.setCutoffFrequency(
            m_audioParameters.airNoiseFrequencyCutoff, m_audioSampleRate);

        m_filters[i].derivative.m_dt = 1 / m_audioSampleRate;

        m_filters[i].inputDcFilter.setCutoffFrequency(10.0);
        m_filters[i].inputDcFilter.m_dt = 1 / m_audioSampleRate;

        m_filters[i].jitterFilter.initialize(
            10,
            m_audioParameters.inputSampleNoiseFrequencyCutoff,
            m_audioSampleRate);

        m_filters[i].antialiasing.setCutoffFrequency(m_audioParameters.inputLowPassCutoff, m_audioSampleRate);
    }
    m_inputLowPassTarget = m_audioParameters.inputLowPassCutoff;
    m_inputLowPassApplied = m_audioParameters.inputLowPassCutoff;

    m_levelingFilter.p_target = m_audioParameters.levelerTarget;
    m_levelingFilter.p_maxLevel = m_audioParameters.levelerMaxGain;
    m_levelingFilter.p_minLevel = m_audioParameters.levelerMinGain;
    m_antialiasing.setCutoffFrequency(m_audioSampleRate * 0.45f, m_audioSampleRate);

    for (int i = 0; i < m_audioBufferSize; ++i) {
        m_audioBuffer.write(0);
    }
}

void Synthesizer::initializeImpulseResponse(
    const int16_t *impulseResponse,
    unsigned int samples,
    float volume,
    int index)
{
    unsigned int clippedLength = 0;
    for (unsigned int i = 0; i < samples; ++i) {
        if (std::abs(impulseResponse[i]) > 100) {
            clippedLength = i + 1;
        }
    }

    const unsigned int sampleCount = std::min(10000U, clippedLength);
    m_filters[index].convolution.initialize(sampleCount);
    for (unsigned int i = 0; i < sampleCount; ++i) {
        m_filters[index].convolution.getImpulseResponse()[i] =
            volume * impulseResponse[i] / INT16_MAX;
    }
}

void Synthesizer::initializeTurbo(int index, double whineFrequency) {
    m_turboSounds[index].initialize(whineFrequency, m_audioSampleRate, static_cast<uint32_t>(index + 1));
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

    for (int i = 0; i < m_inputChannelCount; ++i) {
        m_inputChannels[i].data.destroy();
        delete[] m_inputChannels[i].transferBuffer;
        m_filters[i].convolution.destroy();
    }

    delete[] m_inputChannels;
    delete[] m_filters;

    m_inputChannels = nullptr;
    m_filters = nullptr;

    m_inputChannelCount = 0;

    for (int i = 0; i < m_controlChannelCount; ++i) {
        m_controlChannels[i].data.destroy();
        delete[] m_controlChannels[i].transferBuffer;
    }
    delete[] m_controlChannels;
    delete[] m_turboSounds;
    m_controlChannels = nullptr;
    m_turboSounds = nullptr;
    m_controlChannelCount = 0;
    m_turboCount = 0;
}

int Synthesizer::readAudioOutput(int samples, int16_t *buffer) {
    int newDataLength;
    {
        std::lock_guard<std::mutex> lock(m_lock0);

        newDataLength = m_audioBuffer.size();
        if (newDataLength >= samples) {
            m_audioBuffer.readAndRemove(samples, buffer);
        }
        else {
            m_audioBuffer.readAndRemove(newDataLength, buffer);
            memset(
                buffer + newDataLength,
                0,
                sizeof(int16_t) * ((size_t)samples - newDataLength));
        }
    }
    // From danieljsinclair/engine-sim 6bf893e: wake the render thread as the ring drains, not only at
    // endInputBlock, so it refills sooner (fewer underruns).
    m_cv0.notify_one();

    const int samplesConsumed = std::min(samples, newDataLength);

    return samplesConsumed;
}

void Synthesizer::waitProcessed() {
    {
        std::unique_lock<std::mutex> lk(m_lock0);
        m_cv0.wait(lk, [this] { return m_processed; });
    }
}

void Synthesizer::writeInput(const double *data) {
    // A new input low-pass cutoff (setAudioParameters) is applied here, on the thread that runs the filter.
    const float lowPass =
        std::min(m_inputLowPassTarget.load(), 0.4f * m_inputSampleRate);
    if (lowPass != m_inputLowPassApplied) {
        for (int i = 0; i < m_inputChannelCount; ++i) {
            m_filters[i].antialiasing.setCutoffFrequency(lowPass, m_audioSampleRate);
        }
        m_inputLowPassApplied = lowPass;
    }

    // The rings are read by the render thread (renderAudio, under m_lock0) while they are written here.
    std::lock_guard<std::mutex> lock(m_lock0);
    m_inputWriteOffset += (double)m_audioSampleRate / m_inputSampleRate;
    if (m_inputWriteOffset >= (double)m_inputBufferSize) {
        m_inputWriteOffset -= (double)m_inputBufferSize;
    }

    for (int i = 0; i < m_inputChannelCount; ++i) {
        RingBuffer<float> &buffer = m_inputChannels[i].data;
        const double lastInputSample = m_inputChannels[i].lastInputSample;
        const size_t baseIndex = buffer.writeIndex();
        const double distance =
            inputDistance(m_inputWriteOffset, m_lastInputSampleOffset);
        double s =
            inputDistance(baseIndex, m_lastInputSampleOffset);
        for (; s <= distance; s += 1.0) {
            if (s >= m_inputBufferSize) s -= m_inputBufferSize;

            const double f = s / distance;
            const double sample = lastInputSample * (1 - f) + data[i] * f;

            buffer.write(m_filters[i].antialiasing.fast_f(static_cast<float>(sample)));
        }

        m_inputChannels[i].lastInputSample = data[i];
    }

    // Turbo controls: the same resampling, unfiltered (they follow data[] after the inputs).
    for (int i = 0; i < m_controlChannelCount; ++i) {
        RingBuffer<float> &buffer = m_controlChannels[i].data;
        const double value = data[m_inputChannelCount + i];
        const double lastInputSample = m_controlChannels[i].lastInputSample;
        const double distance = inputDistance(m_inputWriteOffset, m_lastInputSampleOffset);
        double s = inputDistance(buffer.writeIndex(), m_lastInputSampleOffset);
        for (; s <= distance; s += 1.0) {
            if (s >= m_inputBufferSize) s -= m_inputBufferSize;
            const double f = s / distance;
            buffer.write(static_cast<float>(lastInputSample * (1 - f) + value * f));
        }
        m_controlChannels[i].lastInputSample = value;
    }

    m_lastInputSampleOffset = m_inputWriteOffset;
}

void Synthesizer::endInputBlock() {
    // The same lock as renderAudio's: both touch the input rings, m_inputSamplesRead and m_processed.
    std::unique_lock<std::mutex> lk(m_lock0);

    for (int i = 0; i < m_inputChannelCount; ++i) {
        m_inputChannels[i].data.removeBeginning(m_inputSamplesRead);
    }
    for (int i = 0; i < m_controlChannelCount; ++i) {
        m_controlChannels[i].data.removeBeginning(m_inputSamplesRead);
    }

    if (m_inputChannelCount != 0) {
        m_latency = m_inputChannels[0].data.size();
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

#undef max
void Synthesizer::renderAudio() {
    std::unique_lock<std::mutex> lk0(m_lock0);

    m_cv0.wait(lk0, [this] {
        // Without an input channel (an engine with no exhaust system) there is nothing to render, ever.
        const bool inputAvailable =
            m_inputChannelCount > 0
            && m_inputChannels[0].data.size() > 0
            && m_audioBuffer.size() < 2000;
        return !m_run || (inputAvailable && !m_processed);
    });

    const int n = (m_inputChannelCount > 0)
        ? std::min(
            std::max(0, 2000 - (int)m_audioBuffer.size()),
            (int)m_inputChannels[0].data.size())
        : 0;

    for (int i = 0; i < m_inputChannelCount; ++i) {
        m_inputChannels[i].data.read(n, m_inputChannels[i].transferBuffer);
    }
    for (int i = 0; i < m_controlChannelCount; ++i) {
        m_controlChannels[i].data.read(n, m_controlChannels[i].transferBuffer);
    }
    
    m_inputSamplesRead = n;
    m_processed = true;
    m_renderParameters = m_audioParameters;  // setAudioParameters may change them once the lock is let go

    lk0.unlock();

    for (int i = 0; i < m_inputChannelCount; ++i) {
        m_filters[i].airNoiseLowPass.setCutoffFrequency(
            static_cast<float>(m_renderParameters.airNoiseFrequencyCutoff), m_audioSampleRate);
        m_filters[i].jitterFilter.setJitterScale(m_renderParameters.inputSampleNoise);
    }

    // Rendered outside the lock, handed over under it: readAudioOutput takes from the same ring.
    m_rendered.resize(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        m_rendered[static_cast<size_t>(i)] = renderAudio(i);
    }
    {
        std::lock_guard<std::mutex> lock(m_lock0);
        for (int i = 0; i < n; ++i) {
            m_audioBuffer.write(m_rendered[static_cast<size_t>(i)]);
        }
    }

    m_cv0.notify_one();
}

int Synthesizer::pendingInputSamples() {
    std::lock_guard<std::mutex> lock(m_lock0);
    return (m_inputChannelCount > 0) ? static_cast<int>(m_inputChannels[0].data.size()) : 0;
}

double Synthesizer::getLatency() const {
    return (double)m_latency / m_audioSampleRate;
}

int Synthesizer::inputDelta(int s1, int s0) const {
    return (s1 < s0)
        ? m_inputBufferSize - s0 + s1
        : s1 - s0;
}

double Synthesizer::inputDistance(double s1, double s0) const {
    return (s1 < s0)
        ? (double)m_inputBufferSize - s0 + s1
        : s1 - s0;
}

void Synthesizer::setInputSampleRate(double sampleRate) {
    if (sampleRate != m_inputSampleRate) {
        std::lock_guard<std::mutex> lock(m_lock0);
        m_inputSampleRate = sampleRate;
    }
}

int16_t Synthesizer::renderAudio(int inputSample) {
    const float airNoise = m_renderParameters.airNoise;
    const float dF_F_mix = m_renderParameters.dF_F_mix;
    const float convAmount = m_renderParameters.convolution;

    float signal = 0;
    for (int i = 0; i < m_inputChannelCount; ++i) {

        const float jitteredSample =
            m_filters[i].jitterFilter.fast_f(m_inputChannels[i].transferBuffer[inputSample]);

        const float f_in = jitteredSample;
        const float f_dc = m_filters[i].inputDcFilter.fast_f(f_in);
        const float f = f_in - f_dc;
        const float f_p = m_filters[i].derivative.f(f_in);

        const float noise = static_cast<float>(m_noise.bipolar());
        const float r =
            m_filters[i].airNoiseLowPass.fast_f(noise);
        const float r_mixed =
            airNoise * r + (1 - airNoise);

        float v_in =
            f_p * dF_F_mix
            + f * r_mixed * (1 - dF_F_mix);
        if (std::fpclassify(v_in) == FP_SUBNORMAL) {
            v_in = 0;
        }

        // The dry part is delayed by the convolution's latency (kBlock samples on the FFT path), otherwise a
        // partial mix is comb-filtered
        const float wet = m_filters[i].convolution.f(v_in);
        const float v =
            convAmount * wet
            + (1 - convAmount) * m_filters[i].convolution.getAlignedInput();

        signal += v;
    }

    signal = m_antialiasing.fast_f(signal);

    m_levelingFilter.p_target = m_renderParameters.levelerTarget;
    float v_leveled = m_levelingFilter.f(signal) * m_renderParameters.volume;

    // Turbos join after the leveler, so the engine's gain doesn't pump on a whine or a blow-off; with a turbo the
    // engine leaves some headroom for it. Without one the output is unchanged.
    if (m_turboCount > 0) {
        constexpr float EngineShare = 0.75f;
        constexpr float TurboShare = 0.35f;
        float turbo = 0;
        float controls[Turbocharger::ControlCount];
        for (int t = 0; t < m_turboCount; ++t) {
            for (int k = 0; k < Turbocharger::ControlCount; ++k) {
                controls[k] = m_controlChannels[t * Turbocharger::ControlCount + k].transferBuffer[inputSample];
            }
            turbo += m_turboSounds[t].render(controls);
        }
        v_leveled = EngineShare * v_leveled
            + TurboShare * turbo * m_renderParameters.levelerTarget * m_renderParameters.volume;
    }

    int r_int = std::lround(v_leveled);
    if (r_int > INT16_MAX) {
        r_int = INT16_MAX;
    }
    else if (r_int < INT16_MIN) {
        r_int = INT16_MIN;
    }

    return static_cast<int16_t>(r_int);
}

double Synthesizer::getLevelerGain() {
    std::lock_guard<std::mutex> lock(m_lock0);
    return m_levelingFilter.getAttenuation();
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
