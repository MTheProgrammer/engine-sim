#include "../include/yds_sdl_window_system.h"

#include "../include/yds_sdl_input_system.h"

#include <SDL.h>

// ---- ysSdlWindow

bool ysSdlWindow::s_createHidden = false;

ysSdlWindow::ysSdlWindow() : ysWindow(Platform::Sdl) {
    m_window = nullptr;
}

ysSdlWindow::~ysSdlWindow() {
    if (m_window != nullptr) SDL_DestroyWindow(m_window);
}

ysError ysSdlWindow::InitializeWindow(ysWindow *parent, const char *title, WindowStyle style, int x, int y, int width, int height, ysMonitor *monitor) {
    YDS_ERROR_DECLARE("InitializeWindow");

    if (!CheckCompatibility(parent)) return YDS_ERROR_RETURN(ysError::IncompatiblePlatforms);

    YDS_NESTED_ERROR_CALL(ysWindow::InitializeWindow(parent, title, style, x, y, width, height, monitor));

    // The window carries the pixel format of the OpenGL context made for it later (ysOpenGLSdlContext): a core
    // profile of the version every platform has (macOS stops at 4.1), multisampled when the driver can.
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE;
    if (style == WindowStyle::Fullscreen) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    else if (style == WindowStyle::Popup) flags |= SDL_WINDOW_BORDERLESS;

    if (s_createHidden) flags |= SDL_WINDOW_HIDDEN;

    // No larger than the display has room for (a hidden window keeps the size asked for: a test wants the same
    // picture on every machine).
    SDL_Rect usable;
    if (!s_createHidden && style == WindowStyle::Windowed && SDL_GetDisplayUsableBounds(0, &usable) == 0) {
        if (width > usable.w) width = usable.w;
        if (height > usable.h - 40) height = usable.h - 40;  // the title bar
    }

    // A window at (0, 0) would sit under the menu or title bar: let the system place it.
    const int px = (x == 0 && y == 0) ? SDL_WINDOWPOS_CENTERED : x;
    const int py = (x == 0 && y == 0) ? SDL_WINDOWPOS_CENTERED : y;

    for (int samples = 8; samples >= 0 && m_window == nullptr; samples = (samples > 1) ? samples / 2 : samples - 1) {
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, samples > 1 ? 1 : 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, samples > 1 ? samples : 0);
        m_window = SDL_CreateWindow(title, px, py, width, height, flags);
        if (samples <= 1) break;
    }

    if (m_window == nullptr) return YDS_ERROR_RETURN_MSG(ysError::CouldNotCreateContext, SDL_GetError());

    SDL_GetWindowPosition(m_window, &m_locationx, &m_locationy);
    SDL_GetWindowSize(m_window, &m_width, &m_height);

    return YDS_ERROR_RETURN(ysError::None);
}

ysError ysSdlWindow::InitializeWindow(ysWindow *parent, const char *title, WindowStyle style, ysMonitor *monitor) {
    YDS_ERROR_DECLARE("InitializeWindow");

    YDS_NESTED_ERROR_CALL(InitializeWindow(parent, title, style, monitor->GetOriginX(), monitor->GetOriginY(), monitor->GetPhysicalWidth(), monitor->GetPhysicalHeight(), monitor));

    return YDS_ERROR_RETURN(ysError::None);
}

void ysSdlWindow::Close() {
    ysWindow::Close();
    if (m_window != nullptr) SDL_HideWindow(m_window);
}

void ysSdlWindow::SetState(WindowState state) {
    ysWindow::SetState(state);
    if (m_window == nullptr) return;

    switch (state) {
    case WindowState::Visible:
        SDL_ShowWindow(m_window);
        break;
    case WindowState::Hidden:
        SDL_HideWindow(m_window);
        break;
    case WindowState::Maximized:
        SDL_ShowWindow(m_window);
        SDL_MaximizeWindow(m_window);
        break;
    case WindowState::Minimized:
        SDL_MinimizeWindow(m_window);
        break;
    default:
        break;
    }
}

bool ysSdlWindow::SetWindowStyle(WindowStyle style) {
    if (m_window == nullptr) return false;
    if (!ysWindow::SetWindowStyle(style)) return false;

    if (style == WindowStyle::Fullscreen) {
        SDL_SetWindowFullscreen(m_window, SDL_WINDOW_FULLSCREEN_DESKTOP);
    }
    else {
        SDL_SetWindowFullscreen(m_window, 0);
        SDL_SetWindowBordered(m_window, style == WindowStyle::Popup ? SDL_FALSE : SDL_TRUE);
    }

    SDL_ShowWindow(m_window);
    SDL_RaiseWindow(m_window);

    return true;
}

void ysSdlWindow::SetTitle(const char *title) {
    ysWindow::SetTitle(title);
    if (m_window != nullptr) SDL_SetWindowTitle(m_window, title);
}

int ysSdlWindow::GetScreenWidth() const {
    if (m_window == nullptr) return 0;

    int w = 0, h = 0;
    SDL_GL_GetDrawableSize(m_window, &w, &h);
    return w;
}

int ysSdlWindow::GetScreenHeight() const {
    if (m_window == nullptr) return 0;

    int w = 0, h = 0;
    SDL_GL_GetDrawableSize(m_window, &w, &h);
    return h;
}

void ysSdlWindow::ScreenToLocal(int &x, int &y) const {
    if (m_window == nullptr) {
        x = y = 0;
        return;
    }

    int wx = 0, wy = 0, ww = 1, wh = 1;
    SDL_GetWindowPosition(m_window, &wx, &wy);
    SDL_GetWindowSize(m_window, &ww, &wh);

    // Window coordinates are in points; the screen (what is drawn to) may have more pixels than that.
    const int sw = GetScreenWidth(), sh = GetScreenHeight();
    const float scale_x = (ww > 0) ? (float)sw / ww : 1.0f;
    const float scale_y = (wh > 0) ? (float)sh / wh : 1.0f;

    x = (int)((x - wx) * scale_x);
    y = sh - (int)((y - wy) * scale_y);
}

bool ysSdlWindow::IsActive() {
    if (m_window == nullptr) return false;
    return (SDL_GetWindowFlags(m_window) & SDL_WINDOW_INPUT_FOCUS) != 0;
}

bool ysSdlWindow::IsVisible() {
    if (m_window == nullptr) return false;
    return (SDL_GetWindowFlags(m_window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED)) == 0;
}

void ysSdlWindow::AL_SetSize(int width, int height) {
    if (m_window != nullptr) SDL_SetWindowSize(m_window, width, height);
}

void ysSdlWindow::AL_SetLocation(int x, int y) {
    if (m_window != nullptr) SDL_SetWindowPosition(m_window, x, y);
}

// ---- ysSdlWindowSystem

ysSdlWindowSystem::ysSdlWindowSystem() : ysWindowSystem(Platform::Sdl) {
    m_confinedTo = nullptr;

    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    SDL_InitSubSystem(SDL_INIT_VIDEO);
}

ysSdlWindowSystem::~ysSdlWindowSystem() {
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

ysError ysSdlWindowSystem::NewWindow(ysWindow **newWindow) {
    YDS_ERROR_DECLARE("NewWindow");

    if (newWindow == nullptr) return YDS_ERROR_RETURN(ysError::InvalidParameter);

    *newWindow = m_windowArray.NewGeneric<ysSdlWindow>();

    return YDS_ERROR_RETURN(ysError::None);
}

ysMonitor *ysSdlWindowSystem::NewMonitor() {
    return m_monitorArray.NewGeneric<ysSdlMonitor>();
}

void ysSdlWindowSystem::SurveyMonitors() {
    ysWindowSystem::SurveyMonitors();

    const int displays = SDL_GetNumVideoDisplays();
    for (int i = 0; i < displays; ++i) {
        SDL_Rect bounds;
        if (SDL_GetDisplayBounds(i, &bounds) != 0) continue;

        ysMonitor *monitor = NewMonitor();
        monitor->SetOrigin(bounds.x, bounds.y);
        monitor->SetLogicalSize(bounds.w, bounds.h);
        monitor->SetPhysicalSize(bounds.w, bounds.h);

        const char *name = SDL_GetDisplayName(i);
        monitor->SetDeviceName(name != nullptr ? name : "display");
        monitor->CalculateScaling();
    }
}

ysSdlWindow *ysSdlWindowSystem::FindWindow(unsigned int sdlWindowId) {
    for (int i = 0; i < m_windowArray.GetNumObjects(); i++) {
        ysSdlWindow *window = static_cast<ysSdlWindow *>(m_windowArray.Get(i));
        if (window->GetSdlWindow() != nullptr && SDL_GetWindowID(window->GetSdlWindow()) == sdlWindowId) {
            return window;
        }
    }

    return nullptr;
}

void ysSdlWindowSystem::ProcessMessages() {
    ysSdlInputSystem *inputSystem = static_cast<ysSdlInputSystem *>(GetInputSystem());

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_QUIT:
            for (int i = m_windowArray.GetNumObjects() - 1; i >= 0; --i) {
                ysWindow *window = m_windowArray.Get(i);
                if (!window->IsOpen()) continue;
                window->OnCloseWindow();
                CloseWindow(window);
            }
            break;
        case SDL_WINDOWEVENT:
        {
            ysSdlWindow *target = FindWindow(event.window.windowID);
            if (target == nullptr) break;

            switch (event.window.event) {
            case SDL_WINDOWEVENT_CLOSE:
                target->OnCloseWindow();
                CloseWindow(target);
                break;
            case SDL_WINDOWEVENT_SIZE_CHANGED:
                target->OnResizeWindow(target->GetScreenWidth(), target->GetScreenHeight());
                break;
            case SDL_WINDOWEVENT_MOVED:
                target->OnMoveWindow(event.window.data1, event.window.data2);
                break;
            case SDL_WINDOWEVENT_FOCUS_GAINED:
                target->OnActivate();
                break;
            case SDL_WINDOWEVENT_FOCUS_LOST:
                target->OnDeactivate();
                if (inputSystem != nullptr) inputSystem->ReleaseAll();
                break;
            default:
                break;
            }

            break;
        }
        case SDL_KEYDOWN:
        case SDL_KEYUP:
        case SDL_MOUSEMOTION:
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
        case SDL_MOUSEWHEEL:
            if (inputSystem != nullptr) inputSystem->ProcessEvent(&event);
            break;
        default:
            break;
        }
    }
}

void ysSdlWindowSystem::SetCursorPosition(int x, int y) {
    SDL_WarpMouseGlobal(x, y);
}

void ysSdlWindowSystem::ConfineCursor(ysWindow *window) {
    if (IsCursorConfined()) return;

    ysWindowSystem::ConfineCursor(window);

    m_confinedTo = window;
    SDL_SetWindowGrab(static_cast<ysSdlWindow *>(window)->GetSdlWindow(), SDL_TRUE);
}

void ysSdlWindowSystem::ReleaseCursor() {
    if (!IsCursorConfined()) return;

    ysWindowSystem::ReleaseCursor();

    if (m_confinedTo != nullptr) {
        SDL_SetWindowGrab(static_cast<ysSdlWindow *>(m_confinedTo)->GetSdlWindow(), SDL_FALSE);
        m_confinedTo = nullptr;
    }
}

void ysSdlWindowSystem::SetCursorVisible(bool visible) {
    if (visible == IsMouseVisible()) return;

    ysWindowSystem::SetCursorVisible(visible);
    SDL_ShowCursor(visible ? SDL_ENABLE : SDL_DISABLE);
}
