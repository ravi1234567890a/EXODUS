// Flies the game's own planet view from orbit to the ground and back, looking straight down, and checks each picture.
// The normals debug view paints every surface some colour and leaves the sky black, and below half a planet radius the
// planet fills the view, so a black pixel is a hole or a crack. A standing camera must see none. A moving one now and
// then sees a pinhole of one pixel between patches (KNOWN_ISSUES.md), so those are allowed, but nothing larger or more
// frequent. Also checks that a standing camera settles on a picture
// that stops changing, that a second trip needs no more memory than the first, and (through --validation) that Vulkan
// has no complaints. How often the picture jumps between frames is printed, not judged. Shadows are off to keep the run
// short, and the debug view skips the atmosphere; planet_smoke covers both.
#include "app/application.h"
#include "core/memory.h"
#include "planet_view.h"
#include "platform/image_io.h"
#include "render/terrain_renderer.h"

#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <vector>

using namespace exo;

namespace {

constexpr f64 kOrbit = 400e3; // metres. Much higher, and space shows in the corners of the view.
constexpr f64 kStep = 0.05;   // seconds of flight per frame
constexpr f64 kGround = 2.5;
constexpr int kTrips = 2;
constexpr size_t kPinhole = 2;   // most black pixels a moving picture may have
constexpr u32 kStillFrames = 30; // unchanged for this long: everything has arrived
constexpr u32 kSettleLimit = 3000;
constexpr int kChanged = 24; // a colour channel moving further than this counts as a changed pixel

struct Footprint {
    size_t streamed = 0;
    u64 gpuReserved = 0, process = 0;
};

class Descent final : public Application {
public:
    Descent(std::string captures) : Application("EXODUS descent test"), m_captures(std::move(captures)) {}

    // After run(). Returns whether everything held.
    bool report() const {
        bool ok = m_finished;
        const auto check = [&](bool holds, const char* what) {
            std::printf("%s  %s\n", holds ? "ok    " : "FAILED", what);
            ok = ok && holds;
        };
        check(m_finished, "the flight reached its end");
        check(m_emptyFrames == 0 && m_pictures > 0, "something was drawn in every picture");
        std::printf("      %u pictures, %u with holes, at most %zu black pixels (first at %.0f m)\n", m_pictures,
                    m_holed, m_worstHole, m_firstHoleAltitude);
        check(m_stillHoles == 0, "no holes or cracks while standing");
        check(m_worstHole <= kPinhole && m_holed <= m_pictures / 50, "nothing worse than rare pinholes while moving");
        check(m_unsettled == 0, "terrain stopped arriving at every stop");
        std::printf("      most pixels changed between two still frames: %zu\n", m_worstStill);
        check(m_worstStill == 0, "a standing camera sees a still picture");
        for (size_t i = 0; i < m_footprints.size(); ++i)
            std::printf("      after trip %zu: %zu MiB streamed, %llu MiB of GPU patch store, %llu MiB process\n",
                        i + 1, m_footprints[i].streamed >> 20,
                        static_cast<unsigned long long>(m_footprints[i].gpuReserved >> 20),
                        static_cast<unsigned long long>(m_footprints[i].process >> 20));
        if (m_footprints.size() == kTrips) {
            const Footprint &a = m_footprints.front(), &b = m_footprints.back();
            check(b.streamed <= a.streamed + a.streamed / 10 && b.gpuReserved <= a.gpuReserved + a.gpuReserved / 10,
                  "a second trip needs no more terrain memory than the first");
        } else
            check(false, "both trips were measured");
        std::vector<f64> jumps = m_jumps;
        if (!jumps.empty()) {
            std::sort(jumps.begin(), jumps.end());
            std::printf("      pixels changed per moving frame: median %.1f%%, 99th %.1f%%, most %.1f%% (not judged)\n",
                        100 * jumps[jumps.size() / 2], 100 * jumps[jumps.size() * 99 / 100], 100 * jumps.back());
        }
        return ok;
    }

private:
    enum class Phase { Arrive, Descend, Bottom, Climb, Top };

    Status onStart() override {
        input.bind("fly.up", "key:E");
        input.bind("fly.up", "key:Q*-1");
        input.bind("look.enable", "mouse:3");
        input.bind("look.y", "mouse_y");
        const std::string assets = EXODUS_SOURCE_ASSETS;
        auto planet = game::PlanetView::create(*renderer, *jobs, frames.create({}), assets,
                                               {.seed = 7, .startAltitude = kOrbit, .pixelError = 4.0});
        if (!planet) return Error{planet.error()};
        m_planet = std::move(*planet);
        renderer->settings.debugView = render::DebugView::Normal;
        renderer->settings.shadows.enabled = false;
        return Ok{};
    }

    void onUpdate(f64, f64) override {
        if (!m_planet) return;
        if (m_frame++ == 0) { // turn to look straight down
            input.setMouseButton(3, true);
            input.addMouseMotion({0, 2000});
        } else {
            input.setMouseButton(3, false);
        }
        const bool down = m_phase == Phase::Descend, up = m_phase == Phase::Climb;
        input.setKey(SDL_SCANCODE_Q, down);
        input.setKey(SDL_SCANCODE_E, up);
        m_planet->update(input, kStep);
    }

    void onRender(render::RenderScene& scene) override {
        if (!m_planet) return;
        m_planet->render(scene, viewportSize().y, kStep);
        const f64 altitude = m_planet->altitude();
        const bool moving = m_phase == Phase::Descend || m_phase == Phase::Climb;
        const auto streamed = m_planet->stats().residentBytes;
        const auto drawn = m_planet->patchesDrawn();
        m_still = !moving && drawn > 0 && streamed == m_lastStreamed && drawn == m_lastDrawn ? m_still + 1 : 0;
        m_lastStreamed = streamed;
        m_lastDrawn = drawn;

        // Nothing can be drawn until the six coarsest patches are there.
        if (drawn > 0)
            renderer->requestCapture([this, altitude, moving, still = m_still](uvec2, std::span<const u8> pixels) {
                inspect(pixels, altitude, moving, still > kFadeFrames);
            });

        const bool settled = m_still >= kStillFrames + kFadeFrames;
        const bool gaveUp = !moving && ++m_waited > kSettleLimit;
        if (gaveUp) ++m_unsettled;
        switch (m_phase) {
        case Phase::Arrive:
        case Phase::Top:
            if (!settled && !gaveUp) return;
            if (m_phase == Phase::Top) {
                m_footprints.push_back(
                    {streamed, renderer->terrain().gpuUse().reserved, memory::processResidentBytes()});
                if (static_cast<int>(m_footprints.size()) == kTrips) {
                    m_finished = true;
                    return requestExit();
                }
            }
            return enter(Phase::Descend);
        case Phase::Descend:
            if (altitude <= kGround) enter(Phase::Bottom);
            return;
        case Phase::Bottom:
            if (settled || gaveUp) enter(Phase::Climb);
            return;
        case Phase::Climb:
            if (altitude >= kOrbit) enter(Phase::Top);
            return;
        }
    }

    void enter(Phase next) {
        std::printf("      %s at %.0f m, frame %u, %u patches drawn\n",
                    next == Phase::Descend  ? "descending"
                    : next == Phase::Bottom ? "on the ground"
                    : next == Phase::Climb  ? "climbing"
                                            : "back in orbit",
                    m_planet->altitude(), m_frame, m_planet->patchesDrawn());
        std::fflush(stdout);
        m_phase = next;
        m_still = m_waited = 0;
    }

    void inspect(std::span<const u8> pixels, f64 altitude, bool moving, bool still) {
        const size_t count = pixels.size() / 4;
        size_t black = 0, changed = 0;
        for (size_t i = 0; i < count; ++i) {
            const u8* p = &pixels[4 * i];
            black += p[0] == 0 && p[1] == 0 && p[2] == 0;
            if (m_previous.size() == pixels.size()) {
                const u8* q = &m_previous[4 * i];
                changed += std::abs(p[0] - q[0]) > kChanged || std::abs(p[1] - q[1]) > kChanged ||
                           std::abs(p[2] - q[2]) > kChanged;
            }
        }
        ++m_pictures;
        m_emptyFrames += black == count;
        if (black > 0) {
            m_stillHoles += still;
            if (m_holed++ == 0) {
                m_firstHoleAltitude = altitude;
                (void)savePng(m_captures + "/descent-hole.png", {viewportSize().x, viewportSize().y}, pixels);
            }
            m_worstHole = std::max(m_worstHole, black);
        }
        if (moving && !m_previous.empty()) m_jumps.push_back(static_cast<f64>(changed) / static_cast<f64>(count));
        if (still) m_worstStill = std::max(m_worstStill, changed);
        m_previous.assign(pixels.begin(), pixels.end());
    }

    void onStop() override { m_planet.reset(); }

    static constexpr u32 kFadeFrames = 10; // late patches blend in over a quarter of a second

    std::string m_captures;
    std::unique_ptr<game::PlanetView> m_planet;
    Phase m_phase = Phase::Arrive;
    u32 m_frame = 0, m_still = 0, m_waited = 0, m_lastDrawn = 0;
    size_t m_lastStreamed = 0;
    bool m_finished = false;
    u32 m_pictures = 0, m_holed = 0, m_stillHoles = 0, m_emptyFrames = 0, m_unsettled = 0;
    size_t m_worstHole = 0, m_worstStill = 0;
    f64 m_firstHoleAltitude = 0;
    std::vector<f64> m_jumps;
    std::vector<u8> m_previous;
    std::vector<Footprint> m_footprints;
};

} // namespace

int main(int argc, char** argv) {
    const std::string captures = argc > 1 ? argv[1] : ".";
    std::filesystem::create_directories(captures);
    std::string program = argv[0];
    std::vector<std::string> options = {"--headless", "--validation", "--size", "192x120", "--frames", "1000000"};
    std::vector<char*> arguments{program.data()};
    for (std::string& o : options) arguments.push_back(o.data());
    Descent test(captures);
    const int code = test.run(static_cast<int>(arguments.size()), arguments.data());
    return test.report() && code == 0 ? 0 : 1;
}
