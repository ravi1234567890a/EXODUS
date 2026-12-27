#pragma once
#include "core/result.h"
#include "core/types.h"
#include "platform/input.h"

#include <functional>
#include <memory>
#include <string>

struct SDL_Window;
union SDL_Event;

namespace exo {

struct WindowDesc {
    std::string title = "EXODUS";
    uvec2 size{1600, 1000};
    bool fullscreen = false; // borderless at desktop resolution
};

class Window : NonCopyable {
public:
    static Result<std::unique_ptr<Window>> create(const WindowDesc& desc);
    ~Window();

    void pumpEvents(Input& input); // call once per frame, after Input::beginFrame
    [[nodiscard]] bool closeRequested() const { return m_closeRequested; }
    [[nodiscard]] uvec2 framebufferSize() const; // zero while minimised
    void setMouseCaptured(bool captured);
    void setFullscreen(bool fullscreen);
    [[nodiscard]] SDL_Window* sdl() const { return m_window; }

    std::function<void(const SDL_Event&)> onEvent; // the debug UI listens here

private:
    Window() = default;
    SDL_Window* m_window = nullptr;
    void* m_pad = nullptr; // SDL_Gamepad
    bool m_closeRequested = false;
};

} // namespace exo
