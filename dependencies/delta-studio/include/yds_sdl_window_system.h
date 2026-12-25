#ifndef YDS_SDL_WINDOW_SYSTEM_H
#define YDS_SDL_WINDOW_SYSTEM_H

#include "yds_window_system.h"

struct SDL_Window;

// Windows, monitors, the cursor and the event loop through SDL2: the same code on Windows, macOS and Linux.

class ysSdlMonitor : public ysMonitor {
public:
    ysSdlMonitor() : ysMonitor(Platform::Sdl) {}
};

class ysSdlWindow : public ysWindow {
public:
    ysSdlWindow();
    virtual ~ysSdlWindow();

    virtual ysError InitializeWindow(ysWindow *parent, const char *title, WindowStyle style, int x, int y, int width, int height, ysMonitor *monitor) override;
    virtual ysError InitializeWindow(ysWindow *parent, const char *title, WindowStyle style, ysMonitor *monitor) override;

    virtual void Close() override;
    virtual void SetState(WindowState state = WindowState::Visible) override;
    virtual bool SetWindowStyle(WindowStyle style) override;
    virtual void SetTitle(const char *title) override;

    // The size of what is drawn to, in pixels.
    virtual int GetScreenWidth() const override;
    virtual int GetScreenHeight() const override;

    // From the desktop's coordinates (as the mouse's OS position) to the window's, y up from its bottom edge.
    virtual void ScreenToLocal(int &x, int &y) const override;

    virtual bool IsActive() override;
    virtual bool IsVisible() override;

    SDL_Window *GetSdlWindow() const { return m_window; }

    // Windows made from now on are not shown (tests, screenshots).
    static void SetCreateHidden(bool hidden) { s_createHidden = hidden; }

protected:
    virtual void AL_SetSize(int width, int height) override;
    virtual void AL_SetLocation(int x, int y) override;

    SDL_Window *m_window;

    static bool s_createHidden;
};

class ysSdlWindowSystem : public ysWindowSystem {
public:
    ysSdlWindowSystem();
    virtual ~ysSdlWindowSystem();

    virtual ysError NewWindow(ysWindow **window) override;

    virtual ysMonitor *NewMonitor() override;
    virtual void SurveyMonitors() override;

    virtual void ProcessMessages() override;

    virtual void SetCursorPosition(int x, int y) override;
    virtual void ConfineCursor(ysWindow *window) override;
    virtual void ReleaseCursor() override;
    virtual void SetCursorVisible(bool visible) override;

protected:
    ysSdlWindow *FindWindow(unsigned int sdlWindowId);

    ysWindow *m_confinedTo;
};

#endif /* YDS_SDL_WINDOW_SYSTEM_H */
