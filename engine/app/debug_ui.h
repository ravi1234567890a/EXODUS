#pragma once
// Dear ImGui on top of our device. Development tools only; the game's own interface will not use it.
#include "gpu/device.h"

union SDL_Event;

namespace exo {

class Window;

class DebugUi : NonCopyable {
public:
    DebugUi(gpu::Device& device, Window& window, Format targetFormat);
    ~DebugUi();
    void handleEvent(const SDL_Event& e);
    void beginFrame();
    void record(gpu::CommandList& cmd); // inside a pass that has the target bound
    [[nodiscard]] bool wantsInput() const;

private:
    gpu::Device& m_device;
};

} // namespace exo
