#include "../include/yds_sdl_input_system.h"

#include <SDL.h>

ysSdlInputSystem::ysSdlInputSystem() : ysInputSystem(Platform::Sdl) {
    m_keyboard = nullptr;
    m_mouse = nullptr;
}

ysSdlInputSystem::~ysSdlInputSystem() {
    /* void */
}

ysError ysSdlInputSystem::CreateDevices() {
    YDS_ERROR_DECLARE("CreateDevices");

    m_keyboard = CreateDevice(ysInputDevice::InputDeviceType::KEYBOARD, 0);
    m_mouse = CreateDevice(ysInputDevice::InputDeviceType::MOUSE, 0);

    return YDS_ERROR_RETURN(ysError::None);
}

ysInputDevice *ysSdlInputSystem::CreateDevice(ysInputDevice::InputDeviceType type, int id) {
    const char *baseName;
    switch (type) {
    case ysInputDevice::InputDeviceType::KEYBOARD:
        baseName = "KEYBOARD";
        break;
    case ysInputDevice::InputDeviceType::MOUSE:
        baseName = "MOUSE";
        break;
    default:
        baseName = "HID";
    }

    const int deviceID = (id >= 0) ? id : GetNextDeviceID(type);

    char deviceName[ysInputDevice::MAX_NAME_LENGTH];
    snprintf(deviceName, sizeof(deviceName), "%s%03d", baseName, deviceID);

    ysSdlInputDevice *newDevice = m_inputDeviceArray.NewGeneric<ysSdlInputDevice>();
    newDevice->SetName(deviceName);
    newDevice->SetType(type);
    newDevice->SetDeviceID(deviceID);
    newDevice->SetGeneric(false);
    newDevice->SetConnected(true);

    RegisterDevice(newDevice);

    return newDevice;
}

void ysSdlInputSystem::ReleaseAll() {
    if (m_keyboard != nullptr) {
        ysKeyboard *keyboard = m_keyboard->GetAsKeyboard();
        for (int i = 0; i < (int)ysKey::Code::Count; ++i) {
            const ysKey *key = keyboard->GetKey((ysKey::Code)i);
            if (key->IsDown()) keyboard->SetKeyState((ysKey::Code)i, ysKey::State::UpTransition, key->m_configuration);
        }
    }

    if (m_mouse != nullptr) {
        ysMouse *mouse = m_mouse->GetAsMouse();
        for (int i = 0; i < (int)ysMouse::Button::Count; ++i) {
            if (mouse->IsDown((ysMouse::Button)i)) {
                mouse->UpdateButton((ysMouse::Button)i, ysMouse::ButtonState::UpTransition);
            }
        }
    }
}

void ysSdlInputSystem::ProcessEvent(const SDL_Event *event) {
    if (m_keyboard == nullptr || m_mouse == nullptr) return;

    ysKeyboard *keyboard = m_keyboard->GetAsKeyboard();
    ysMouse *mouse = m_mouse->GetAsMouse();

    switch (event->type) {
    case SDL_KEYDOWN:
    case SDL_KEYUP:
    {
        const ysKey::Code code = TranslateKey((int)event->key.keysym.sym);
        if (code == ysKey::Code::Undefined) break;

        ysKey::Variation variation = keyboard->GetKey(code)->m_configuration;
        switch (event->key.keysym.sym) {
        case SDLK_LSHIFT: case SDLK_LCTRL: case SDLK_LALT:
            variation = ysKey::Variation::Left;
            break;
        case SDLK_RSHIFT: case SDLK_RCTRL: case SDLK_RALT:
            variation = ysKey::Variation::Right;
            break;
        default:
            break;
        }

        keyboard->SetKeyState(
            code,
            (event->type == SDL_KEYDOWN) ? ysKey::State::DownTransition : ysKey::State::UpTransition,
            variation);
        break;
    }
    case SDL_MOUSEMOTION:
    {
        int gx = 0, gy = 0;
        SDL_GetGlobalMouseState(&gx, &gy);
        mouse->SetOsPosition(gx, gy);
        mouse->UpdatePosition(event->motion.xrel, event->motion.yrel, true);
        break;
    }
    case SDL_MOUSEWHEEL:
        // A wheel notch is 120 units, as the application was written for.
#if SDL_VERSION_ATLEAST(2, 0, 18)
        mouse->UpdateWheel((int)(event->wheel.preciseY * 120.0f));
#else
        mouse->UpdateWheel(event->wheel.y * 120);
#endif
        break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
    {
        ysMouse::Button button;
        switch (event->button.button) {
        case SDL_BUTTON_LEFT: button = ysMouse::Button::Left; break;
        case SDL_BUTTON_RIGHT: button = ysMouse::Button::Right; break;
        case SDL_BUTTON_MIDDLE: button = ysMouse::Button::Middle; break;
        case SDL_BUTTON_X1: button = ysMouse::Button::Aux_1; break;
        case SDL_BUTTON_X2: button = ysMouse::Button::Aux_2; break;
        default: return;
        }

        int gx = 0, gy = 0;
        SDL_GetGlobalMouseState(&gx, &gy);
        mouse->SetOsPosition(gx, gy);
        mouse->UpdateButton(
            button,
            (event->type == SDL_MOUSEBUTTONDOWN)
                ? ysMouse::ButtonState::DownTransition
                : ysMouse::ButtonState::UpTransition);
        break;
    }
    default:
        break;
    }
}

ysKey::Code ysSdlInputSystem::TranslateKey(int key) {
    if (key >= SDLK_a && key <= SDLK_z) return (ysKey::Code)((int)ysKey::Code::A + (key - SDLK_a));
    if (key >= SDLK_0 && key <= SDLK_9) return (ysKey::Code)((int)ysKey::Code::N0 + (key - SDLK_0));
    if (key >= SDLK_F1 && key <= SDLK_F12) return (ysKey::Code)((int)ysKey::Code::F1 + (key - SDLK_F1));
    if (key >= SDLK_KP_1 && key <= SDLK_KP_9) return (ysKey::Code)((int)ysKey::Code::Numpad1 + (key - SDLK_KP_1));

    switch (key) {
    case SDLK_BACKSPACE: return ysKey::Code::Back;
    case SDLK_TAB: return ysKey::Code::Tab;
    case SDLK_CLEAR: return ysKey::Code::Clear;
    case SDLK_RETURN: case SDLK_KP_ENTER: return ysKey::Code::Return;
    case SDLK_LSHIFT: case SDLK_RSHIFT: return ysKey::Code::Shift;
    case SDLK_LCTRL: case SDLK_RCTRL: return ysKey::Code::Control;
    case SDLK_LALT: case SDLK_RALT: return ysKey::Code::Menu;
    case SDLK_PAUSE: return ysKey::Code::Pause;
    case SDLK_CAPSLOCK: return ysKey::Code::CapsLock;
    case SDLK_ESCAPE: return ysKey::Code::Escape;
    case SDLK_SPACE: return ysKey::Code::Space;
    case SDLK_PAGEUP: return ysKey::Code::PageUp;
    case SDLK_PAGEDOWN: return ysKey::Code::PageDown;
    case SDLK_END: return ysKey::Code::End;
    case SDLK_HOME: return ysKey::Code::Home;
    case SDLK_LEFT: return ysKey::Code::Left;
    case SDLK_UP: return ysKey::Code::Up;
    case SDLK_RIGHT: return ysKey::Code::Right;
    case SDLK_DOWN: return ysKey::Code::Down;
    case SDLK_SELECT: return ysKey::Code::Select;
    case SDLK_PRINTSCREEN: return ysKey::Code::PrintScreen;
    case SDLK_INSERT: return ysKey::Code::Insert;
    case SDLK_DELETE: return ysKey::Code::Delete;
    case SDLK_HELP: return ysKey::Code::Help;
    case SDLK_LGUI: return ysKey::Code::LeftWin;
    case SDLK_RGUI: return ysKey::Code::RightWin;
    case SDLK_APPLICATION: return ysKey::Code::Apps;
    case SDLK_KP_0: return ysKey::Code::Numpad0;
    case SDLK_KP_MULTIPLY: return ysKey::Code::Multiply;
    case SDLK_KP_PLUS: return ysKey::Code::Add;
    case SDLK_KP_MINUS: return ysKey::Code::Subtract;
    case SDLK_KP_PERIOD: return ysKey::Code::Decimal;
    case SDLK_KP_DIVIDE: return ysKey::Code::Divide;
    case SDLK_NUMLOCKCLEAR: return ysKey::Code::NumLock;
    case SDLK_SCROLLLOCK: return ysKey::Code::ScrollLock;
    case SDLK_EQUALS: case SDLK_PLUS: return ysKey::Code::OEM_Plus;
    case SDLK_COMMA: return ysKey::Code::OEM_Comma;
    case SDLK_MINUS: return ysKey::Code::OEM_Minus;
    case SDLK_PERIOD: return ysKey::Code::OEM_Period;
    case SDLK_SEMICOLON: return ysKey::Code::OEM_1;
    case SDLK_SLASH: return ysKey::Code::OEM_2;
    case SDLK_BACKQUOTE: return ysKey::Code::OEM_3;
    case SDLK_LEFTBRACKET: return ysKey::Code::OEM_4;
    case SDLK_BACKSLASH: return ysKey::Code::OEM_5;
    case SDLK_RIGHTBRACKET: return ysKey::Code::OEM_6;
    case SDLK_QUOTE: return ysKey::Code::OEM_7;
    default: return ysKey::Code::Undefined;
    }
}
