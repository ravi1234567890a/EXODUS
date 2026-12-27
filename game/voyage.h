#pragma once
// Where in the star system the player is: the world around them, or the travel drive between two worlds, and the sky
// seen from either. It builds the next world on arrival and carries the game over to it.
#include "body_world.h"
#include "camera_feel.h"
#include "sky_view.h"
#include "universe/travel.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace exo::game {

class Voyage : NonCopyable {
public:
    static constexpr f64 kArrivalClearance = 10'000.0; // metres above the ground at which the drive lets go

    // Starts on the home planet, or with debug.start_on_moon, start_on_desert or start_on_ice on that world. `context` is
    // kept, and what it refers to must outlive the voyage. `view` is the home planet's. Between Device::beginFrame and endFrame.
    static Result<std::unique_ptr<Voyage>> create(BodyWorldContext context, PlanetViewSettings view,
                                                  gameplay::Content content);

    void fixedUpdate(f64 step);
    // `window` may be null. "ship.travel" sets off for the chosen body, "ship.destination" chooses another.
    void update(Input& input, Window* window, f64 delta, f64 alpha);
    // Fills the scene, first building or dropping a world where the journey calls for it. An error leaves no world.
    // Between Device::beginFrame and endFrame.
    [[nodiscard]] Status render(render::RenderScene& scene, u32 viewportHeight, f64 delta);
    void drawHud(f64 delta);
    // Degrees, up and down, for every world from now on.
    void setFieldOfView(f64 degrees) { m_fieldOfView = degrees; }
    // The title screen shows the world without the player in it.
    void setHandsHidden(bool hidden) { m_handsHidden = hidden; }
    // How much the view dips, shakes and moves between seats, 0..1.
    void setCameraMotion(f64 strength) { m_cameraMotion = strength; }

    // The world around the player; null on the way between bodies.
    [[nodiscard]] BodyWorld* world() { return m_world.get(); }
    [[nodiscard]] bool travelling() const { return m_travelling; }
    // The body the player is at, or has set off from.
    [[nodiscard]] u32 body() const { return m_body; }
    [[nodiscard]] const universe::StarSystem& system() const { return m_sky->system(); }
    [[nodiscard]] dvec3 sunDirection() const { return m_sky->sunDirection(); }
    // Where the drive would go from here: the home planet's first moon, or home.
    // Every world the drive reaches from here: home first, or from home its moon first.
    [[nodiscard]] std::vector<u32> destinations() const;
    // Where the drive is set for: the first of destinations() until chooseNext() is called.
    [[nodiscard]] std::optional<u32> destination() const;
    void chooseNext() { ++m_choice; }
    // The desert planet: the next one out from home that can be landed on.
    [[nodiscard]] std::optional<u32> neighbour() const;
    // Sets off at once, from a world. The key does this only from above the air.
    void depart(u32 to);

private:
    explicit Voyage(BodyWorldContext context) : m_context(std::move(context)) {}

    [[nodiscard]] std::string nameOf(u32 body) const; // as saves hold it: empty for home
    [[nodiscard]] std::string shownName(u32 body) const;
    [[nodiscard]] Status build(u32 body);             // the world there, carrying the game on from m_carried

    BodyWorldContext m_context;
    PlanetViewSettings m_home;
    gameplay::Content m_content;
    std::unique_ptr<BodyWorld> m_world;
    std::unique_ptr<SkyView> m_sky;
    std::unique_ptr<universe::TravelDrive> m_drive;
    gameplay::GameState m_carried; // the game, between worlds
    u32 m_body = 0, m_to = 0;
    u32 m_choice = 0; // into destinations()
    f64 m_hull = 1.0;
    bool m_travelling = false, m_handsHidden = false;
    f64 m_fieldOfView = 60.0, m_cameraMotion = 1.0;
    CameraFeel m_feel;
    std::optional<u32> m_loadAt; // a save from another body: build that world, then load
};

} // namespace exo::game
