#ifndef YDS_SDL_AUDIO_H
#define YDS_SDL_AUDIO_H

#include "yds_audio_buffer.h"
#include "yds_audio_device.h"
#include "yds_audio_source.h"
#include "yds_audio_system.h"

#include <atomic>
#include <mutex>
#include <vector>

// Audio output through SDL2. A source is a buffer of 16-bit samples that the device's callback plays (once, or round
// and round) into the output, mixed with the other sources; the application writes ahead of the play position
// (GetCurrentWritePosition, LockBufferSegment), as it did with DirectSound.

class ysSdlAudioDevice;

class ysSdlAudioBuffer : public ysAudioBuffer {
public:
    ysSdlAudioBuffer() : ysAudioBuffer(API::Sdl) {}

    virtual ysError Initialize(SampleOffset samples, const ysAudioParameters &parameters) override;
    virtual ysError EditBuffer(void *data) override;
    virtual ysError EditBufferSegment(void *data, SampleOffset samples, SampleOffset offset) override;
    virtual ysError Destroy() override;

    const std::vector<char> &GetData() const { return m_data; }

protected:
    std::vector<char> m_data;
};

class ysSdlAudioSource : public ysAudioSource {
    friend class ysSdlAudioDevice;

public:
    ysSdlAudioSource();
    virtual ~ysSdlAudioSource();

    virtual ysError LockEntireBuffer(void **buffer, SampleOffset *samples) override;
    virtual ysError UnlockBuffer(void *buffer, SampleOffset samples) override;
    virtual ysError LockBufferSegment(SampleOffset offset, SampleOffset samples, void **segment1, SampleOffset *size1, void **segment2, SampleOffset *size2) override;
    virtual ysError UnlockBufferSegments(void *segment1, SampleOffset segment1Size, void *segment2, SampleOffset segment2Size) override;

    virtual ysError SetDataBuffer(ysAudioBuffer *buffer) override;

    virtual ysError SetMode(Mode mode = Mode::Play) override;
    virtual ysError SetVolume(float volume) override;
    virtual ysError SetPan(float pan) override;

    virtual SampleOffset GetCurrentPosition() override;
    virtual SampleOffset GetCurrentWritePosition() override;
    virtual void Seek(SampleOffset offset) override;

    virtual ysError Destroy() override;

protected:
    // Adds this source's next `frames` frames to `out` (interleaved stereo floats). The audio thread, device locked.
    void Mix(float *out, int frames, int outputRate);

    ysSdlAudioDevice *m_device;
    std::vector<int16_t> m_samples;  // m_bufferSize frames of m_audioParameters.m_channelCount channels
    double m_position;               // the play position, in frames (fractional when the rates differ)
    bool m_playing;
    bool m_looping;
    bool m_finished;                 // a PlayOnce source that reached its end
    float m_gainLeft, m_gainRight;
};

class ysSdlAudioDevice : public ysAudioDevice {
    friend class ysSdlAudioSystem;
    friend class ysSdlAudioSource;

public:
    ysSdlAudioDevice();
    virtual ~ysSdlAudioDevice();

    virtual ysAudioBuffer *CreateBuffer(const ysAudioParameters *parameters, SampleOffset size) override;

    virtual ysAudioSource *CreateSource(const ysAudioParameters *parameters, SampleOffset size) override;
    virtual ysAudioSource *CreateSource(ysAudioBuffer *sourceBuffer) override;
    virtual void UpdateAudioSources() override;

    virtual ysError DestroyAudioSource(ysAudioSource *&source) override;

protected:
    bool Open();
    void Close();

    static void Callback(void *userdata, unsigned char *stream, int length);

    std::mutex m_lock;  // the sources' play state, against the audio thread
    unsigned int m_deviceId;
    int m_outputRate;
    int m_callbackFrames;
    std::vector<ysSdlAudioSource *> m_playing;
};

class ysSdlAudioSystem : public ysAudioSystem {
public:
    ysSdlAudioSystem();
    virtual ~ysSdlAudioSystem();

    virtual void EnumerateDevices() override;
    virtual void ConnectDevice(ysAudioDevice *device, ysWindow *windowAssociation) override;
    virtual void ConnectDeviceConsole(ysAudioDevice *device) override;
    virtual void DisconnectDevice(ysAudioDevice *device) override;
};

#endif /* YDS_SDL_AUDIO_H */
