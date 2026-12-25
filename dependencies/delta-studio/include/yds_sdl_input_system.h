#ifndef YDS_SDL_INPUT_SYSTEM_H
#define YDS_SDL_INPUT_SYSTEM_H

#include "yds_input_system.h"

union SDL_Event;

class ysSdlInputDevice : public ysInputDevice {
public:
    ysSdlInputDevice() : ysInputDevice(Platform::Sdl, InputDeviceType::UNKNOWN) {}
    ysSdlInputDevice(InputDeviceType type) : ysInputDevice(Platform::Sdl, type) {}
};

// One keyboard and one mouse, fed from SDL's events (ysSdlWindowSystem::ProcessMessages hands them over).
class ysSdlInputSystem : public ysInputSystem {
public:
    ysSdlInputSystem();
    virtual ~ysSdlInputSystem();

    void ProcessEvent(const SDL_Event *event);

    // Every key and button up: the window lost the focus, and will not see them released.
    void ReleaseAll();

    static ysKey::Code TranslateKey(int sdlKeycode);

protected:
    virtual ysError CreateDevices() override;
    virtual ysInputDevice *CreateDevice(ysInputDevice::InputDeviceType type, int id) override;

    ysInputDevice *m_keyboard;
    ysInputDevice *m_mouse;
};

#endif /* YDS_SDL_INPUT_SYSTEM_H */
