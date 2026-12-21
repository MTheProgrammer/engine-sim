#include "../include/yds_sdl_audio.h"

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>

// ---- ysSdlAudioBuffer

ysError ysSdlAudioBuffer::Initialize(SampleOffset samples, const ysAudioParameters &parameters) {
    YDS_ERROR_DECLARE("Initialize");

    YDS_NESTED_ERROR_CALL(ysAudioBuffer::Initialize(samples, parameters));
    m_data.assign(parameters.GetSizeFromSamples(samples), 0);

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysSdlAudioBuffer::EditBuffer(void *data) {
    YDS_ERROR_DECLARE("EditBuffer");

    if (data == nullptr) return YDS_ERROR_RETURN(ysError::InvalidParameter);
    memcpy(m_data.data(), data, m_data.size());

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysSdlAudioBuffer::EditBufferSegment(void *data, SampleOffset samples, SampleOffset offset) {
    YDS_ERROR_DECLARE("EditBufferSegment");

    if (data == nullptr) return YDS_ERROR_RETURN(ysError::InvalidParameter);
    if (offset + samples > m_samples) return YDS_ERROR_RETURN(ysError::OutOfBounds);

    memcpy(
        m_data.data() + m_audioParameters.GetSizeFromSamples(offset),
        data,
        m_audioParameters.GetSizeFromSamples(samples));

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysSdlAudioBuffer::Destroy() {
    YDS_ERROR_DECLARE("Destroy");

    m_data.clear();
    YDS_NESTED_ERROR_CALL(ysAudioBuffer::Destroy());

    return YDS_ERROR_RETURN(ysError::None);
}

// ---- ysSdlAudioSource

ysSdlAudioSource::ysSdlAudioSource() : ysAudioSource(API::Sdl) {
    m_device = nullptr;
    m_position = 0.0;
    m_playing = false;
    m_looping = false;
    m_finished = false;
    m_gainLeft = m_gainRight = 1.0f;
}

ysSdlAudioSource::~ysSdlAudioSource() {
    /* void */
}

ysError ysSdlAudioSource::LockEntireBuffer(void **buffer, SampleOffset *samples) {
    YDS_ERROR_DECLARE("LockEntireBuffer");

    YDS_NESTED_ERROR_CALL(ysAudioSource::LockEntireBuffer(buffer, samples));
    *buffer = m_samples.data();

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysSdlAudioSource::UnlockBuffer(void *buffer, SampleOffset samples) {
    YDS_ERROR_DECLARE("UnlockBuffer");

    YDS_NESTED_ERROR_CALL(ysAudioSource::UnlockBuffer(buffer, samples));

    return YDS_ERROR_RETURN(ysError::None);
}

// The audio thread reads the samples while the application writes others, ahead of the play position: no lock is
// held for the writes (a sample is 16 bits; a torn read is not possible, a late write is a click at worst).
ysError ysSdlAudioSource::LockBufferSegment(
    SampleOffset offset, SampleOffset samples,
    void **segment1, SampleOffset *size1, void **segment2, SampleOffset *size2)
{
    YDS_ERROR_DECLARE("LockBufferSegment");

    if (segment1 != nullptr) *segment1 = nullptr;
    if (segment2 != nullptr) *segment2 = nullptr;
    if (size1 != nullptr) *size1 = 0;
    if (size2 != nullptr) *size2 = 0;

    if (samples == 0) return YDS_ERROR_RETURN(ysError::None);  // nothing to write this frame

    SampleOffset s1 = 0, s2 = 0;
    YDS_NESTED_ERROR_CALL(ysAudioSource::LockBufferSegment(offset, samples, segment1, &s1, segment2, &s2));

    const int channels = m_audioParameters.m_channelCount;
    *segment1 = m_samples.data() + (size_t)(offset % m_bufferSize) * channels;
    *segment2 = (s2 > 0) ? m_samples.data() : nullptr;
    if (size1 != nullptr) *size1 = s1;
    if (size2 != nullptr) *size2 = s2;

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysSdlAudioSource::UnlockBufferSegments(
    void *segment1, SampleOffset segment1Size,
    void *segment2, SampleOffset segment2Size)
{
    YDS_ERROR_DECLARE("UnlockBufferSegments");

    if (segment1 == nullptr && segment2 == nullptr) return YDS_ERROR_RETURN(ysError::None);

    YDS_NESTED_ERROR_CALL(ysAudioSource::UnlockBufferSegments(segment1, segment1Size, segment2, segment2Size));

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysSdlAudioSource::SetDataBuffer(ysAudioBuffer *buffer) {
    YDS_ERROR_DECLARE("SetDataBuffer");

    YDS_NESTED_ERROR_CALL(ysAudioSource::SetDataBuffer(buffer));

    if (buffer != nullptr && buffer->GetAudioParameters()->m_bitsPerSample == 16) {
        const std::vector<char> &data = static_cast<ysSdlAudioBuffer *>(buffer)->GetData();
        const size_t bytes = std::min(data.size(), m_samples.size() * sizeof(int16_t));

        std::lock_guard<std::mutex> lock(m_device->m_lock);
        memcpy(m_samples.data(), data.data(), bytes);
    }

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysSdlAudioSource::SetMode(Mode mode) {
    YDS_ERROR_DECLARE("SetMode");

    YDS_NESTED_ERROR_CALL(ysAudioSource::SetMode(mode));

    std::lock_guard<std::mutex> lock(m_device->m_lock);
    switch (mode) {
    case Mode::Play:
    case Mode::PlayOnce:
        m_playing = true;
        m_looping = false;
        m_finished = false;
        break;
    case Mode::Loop:
        m_playing = true;
        m_looping = true;
        m_finished = false;
        break;
    default:
        m_playing = false;
        break;
    }

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysSdlAudioSource::SetVolume(float volume) {
    YDS_ERROR_DECLARE("SetVolume");

    YDS_NESTED_ERROR_CALL(ysAudioSource::SetVolume(volume));

    std::lock_guard<std::mutex> lock(m_device->m_lock);
    m_gainLeft = m_volume * std::min(1.0f, 1.0f - m_pan);
    m_gainRight = m_volume * std::min(1.0f, 1.0f + m_pan);

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysSdlAudioSource::SetPan(float pan) {
    YDS_ERROR_DECLARE("SetPan");

    YDS_NESTED_ERROR_CALL(ysAudioSource::SetPan(pan));
    YDS_NESTED_ERROR_CALL(SetVolume(m_volume));

    return YDS_ERROR_RETURN(ysError::None);
}

SampleOffset ysSdlAudioSource::GetCurrentPosition() {
    std::lock_guard<std::mutex> lock(m_device->m_lock);
    return (m_bufferSize > 0) ? (SampleOffset)m_position % m_bufferSize : 0;
}

// What the next callback will read must not be written to: the play position plus one callback's worth.
SampleOffset ysSdlAudioSource::GetCurrentWritePosition() {
    std::lock_guard<std::mutex> lock(m_device->m_lock);
    if (m_bufferSize == 0) return 0;

    const double perOutputFrame = (double)m_audioParameters.m_sampleRate / m_device->m_outputRate;
    const SampleOffset ahead = (SampleOffset)std::ceil(m_device->m_callbackFrames * perOutputFrame) + 1;
    return ((SampleOffset)m_position + ahead) % m_bufferSize;
}

void ysSdlAudioSource::Seek(SampleOffset offset) {
    std::lock_guard<std::mutex> lock(m_device->m_lock);
    m_position = (m_bufferSize > 0) ? (double)(offset % m_bufferSize) : 0.0;
}

ysError ysSdlAudioSource::Destroy() {
    YDS_ERROR_DECLARE("Destroy");

    {
        std::lock_guard<std::mutex> lock(m_device->m_lock);
        m_playing = false;
    }

    YDS_NESTED_ERROR_CALL(ysAudioSource::Destroy());

    return YDS_ERROR_RETURN(ysError::None);
}

void ysSdlAudioSource::Mix(float *out, int frames, int outputRate) {
    if (!m_playing || m_bufferSize == 0) return;

    const int channels = m_audioParameters.m_channelCount;
    const double step = (double)m_audioParameters.m_sampleRate / outputRate;
    const double length = (double)m_bufferSize;
    const float scale = 1.0f / 32768.0f;

    for (int i = 0; i < frames; ++i) {
        if (m_position >= length) {
            if (!m_looping) {
                m_playing = false;
                m_finished = true;
                break;
            }

            m_position = std::fmod(m_position, length);
        }

        // Linear interpolation between frames (exact when the rates match).
        const size_t i0 = (size_t)m_position;
        const size_t i1 = (i0 + 1 < m_bufferSize) ? i0 + 1 : (m_looping ? 0 : i0);
        const float t = (float)(m_position - (double)i0);

        const int16_t *f0 = &m_samples[i0 * channels];
        const int16_t *f1 = &m_samples[i1 * channels];
        const float left = (f0[0] + (f1[0] - f0[0]) * t) * scale;
        const float right = (channels > 1) ? (f0[1] + (f1[1] - f0[1]) * t) * scale : left;

        out[i * 2 + 0] += left * m_gainLeft;
        out[i * 2 + 1] += right * m_gainRight;

        m_position += step;
    }
}

// ---- ysSdlAudioDevice

ysSdlAudioDevice::ysSdlAudioDevice() : ysAudioDevice(API::Sdl) {
    m_deviceId = 0;
    m_outputRate = 44100;
    m_callbackFrames = 512;
}

ysSdlAudioDevice::~ysSdlAudioDevice() {
    Close();
}

bool ysSdlAudioDevice::Open() {
    if (m_deviceId != 0) return true;

    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = 44100;
    want.format = AUDIO_F32SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = &ysSdlAudioDevice::Callback;
    want.userdata = this;

    m_deviceId = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
    if (m_deviceId == 0) return false;  // no sound card (a CI machine): the sources stay silent

    m_outputRate = have.freq;
    m_callbackFrames = have.samples;

    SDL_PauseAudioDevice(m_deviceId, 0);
    return true;
}

void ysSdlAudioDevice::Close() {
    if (m_deviceId != 0) {
        SDL_CloseAudioDevice(m_deviceId);
        m_deviceId = 0;
    }
}

void ysSdlAudioDevice::Callback(void *userdata, unsigned char *stream, int length) {
    ysSdlAudioDevice *device = static_cast<ysSdlAudioDevice *>(userdata);
    float *out = reinterpret_cast<float *>(stream);
    const int frames = length / (int)(2 * sizeof(float));

    memset(stream, 0, (size_t)length);

    std::lock_guard<std::mutex> lock(device->m_lock);
    for (ysSdlAudioSource *source : device->m_playing) {
        source->Mix(out, frames, device->m_outputRate);
    }

    for (int i = 0; i < frames * 2; ++i) {
        out[i] = std::max(-1.0f, std::min(1.0f, out[i]));
    }
}

ysAudioBuffer *ysSdlAudioDevice::CreateBuffer(const ysAudioParameters *parameters, SampleOffset size) {
    ysSdlAudioBuffer *newBuffer = m_audioBuffers.NewGeneric<ysSdlAudioBuffer>();
    newBuffer->Initialize(size, *parameters);

    return newBuffer;
}

ysAudioSource *ysSdlAudioDevice::CreateSource(const ysAudioParameters *parameters, SampleOffset size) {
    ysSdlAudioSource *newSource = m_audioSources.NewGeneric<ysSdlAudioSource>();
    newSource->m_device = this;
    newSource->m_bufferSize = size;
    newSource->m_audioParameters = *parameters;
    newSource->m_samples.assign((size_t)size * parameters->m_channelCount, 0);

    std::lock_guard<std::mutex> lock(m_lock);
    m_playing.push_back(newSource);

    return newSource;
}

ysAudioSource *ysSdlAudioDevice::CreateSource(ysAudioBuffer *sourceBuffer) {
    ysAudioSource *newSource = CreateSource(sourceBuffer->GetAudioParameters(), sourceBuffer->GetSampleCount());
    newSource->SetDataBuffer(sourceBuffer);

    return newSource;
}

ysError ysSdlAudioDevice::DestroyAudioSource(ysAudioSource *&source) {
    YDS_ERROR_DECLARE("DestroyAudioSource");

    if (source != nullptr) {
        std::lock_guard<std::mutex> lock(m_lock);
        m_playing.erase(
            std::remove(m_playing.begin(), m_playing.end(), static_cast<ysSdlAudioSource *>(source)),
            m_playing.end());
    }

    YDS_NESTED_ERROR_CALL(ysAudioDevice::DestroyAudioSource(source));

    return YDS_ERROR_RETURN(ysError::None);
}

// A source played once is deleted when it has finished.
void ysSdlAudioDevice::UpdateAudioSources() {
    for (int i = m_audioSources.GetNumObjects() - 1; i >= 0; --i) {
        ysSdlAudioSource *source = static_cast<ysSdlAudioSource *>(m_audioSources.Get(i));

        bool finished = false;
        {
            std::lock_guard<std::mutex> lock(m_lock);
            finished = source->GetBufferMode() == ysAudioSource::Mode::PlayOnce && source->m_finished;
        }

        if (finished) {
            ysAudioSource *base = source;
            DestroyAudioSource(base);
        }
    }
}

// ---- ysSdlAudioSystem

ysSdlAudioSystem::ysSdlAudioSystem() : ysAudioSystem(API::Sdl) {
    SDL_InitSubSystem(SDL_INIT_AUDIO);
}

ysSdlAudioSystem::~ysSdlAudioSystem() {
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

// The system's default output is the one device.
void ysSdlAudioSystem::EnumerateDevices() {
    ysAudioSystem::EnumerateDevices();

    ysSdlAudioDevice *device = m_devices.NewGeneric<ysSdlAudioDevice>();
    device->SetDeviceName("default");
}

void ysSdlAudioSystem::ConnectDevice(ysAudioDevice *device, ysWindow *windowAssociation) {
    ysAudioSystem::ConnectDevice(device, windowAssociation);
    static_cast<ysSdlAudioDevice *>(device)->Open();
}

void ysSdlAudioSystem::ConnectDeviceConsole(ysAudioDevice *device) {
    ysAudioSystem::ConnectDeviceConsole(device);
    static_cast<ysSdlAudioDevice *>(device)->Open();
}

void ysSdlAudioSystem::DisconnectDevice(ysAudioDevice *device) {
    static_cast<ysSdlAudioDevice *>(device)->Close();
    ysAudioSystem::DisconnectDevice(device);
}
