#include "platform/window.h"

#include <SDL3/SDL.h>

namespace exo {

Result<std::unique_ptr<Window>> Window::create(const WindowDesc& desc) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) return Error{std::string("SDL_Init: ") + SDL_GetError()};
    std::unique_ptr<Window> w(new Window);
    SDL_WindowFlags flags = SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (desc.fullscreen) flags |= SDL_WINDOW_FULLSCREEN;
    w->m_window =
        SDL_CreateWindow(desc.title.c_str(), static_cast<int>(desc.size.x), static_cast<int>(desc.size.y), flags);
    if (!w->m_window) return Error{std::string("SDL_CreateWindow: ") + SDL_GetError()};
    return w;
}

Window::~Window() {
    if (m_pad) SDL_CloseGamepad(static_cast<SDL_Gamepad*>(m_pad));
    if (m_window) SDL_DestroyWindow(m_window);
    SDL_Quit();
}

void Window::pumpEvents(Input& input) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (onEvent) onEvent(e);
        switch (e.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: m_closeRequested = true; break;
        case SDL_EVENT_WINDOW_FOCUS_LOST: input.releaseAll(); break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
            if (!e.key.repeat) input.setKey(static_cast<u32>(e.key.scancode), e.key.down);
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP: input.setMouseButton(e.button.button, e.button.down); break;
        case SDL_EVENT_MOUSE_MOTION: input.addMouseMotion({e.motion.xrel, e.motion.yrel}); break;
        case SDL_EVENT_MOUSE_WHEEL: input.addWheel(e.wheel.y); break;
        case SDL_EVENT_GAMEPAD_ADDED:
            if (!m_pad) m_pad = SDL_OpenGamepad(e.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            if (m_pad && SDL_GetGamepadID(static_cast<SDL_Gamepad*>(m_pad)) == e.gdevice.which) {
                SDL_CloseGamepad(static_cast<SDL_Gamepad*>(m_pad));
                m_pad = nullptr;
                input.releaseAll();
            }
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP: input.setPadButton(e.gbutton.button, e.gbutton.down); break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            input.setPadAxis(e.gaxis.axis, static_cast<f32>(e.gaxis.value) / 32767.0f);
            break;
        default: break;
        }
    }
}

uvec2 Window::framebufferSize() const {
    if (SDL_GetWindowFlags(m_window) & SDL_WINDOW_MINIMIZED) return uvec2(0);
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(m_window, &w, &h);
    return uvec2(static_cast<u32>(w), static_cast<u32>(h));
}

void Window::setMouseCaptured(bool captured) { SDL_SetWindowRelativeMouseMode(m_window, captured); }
void Window::setFullscreen(bool fullscreen) { SDL_SetWindowFullscreen(m_window, fullscreen); }

} // namespace exo
