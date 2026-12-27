#include "body_world.h"

namespace exo::game {

Result<std::unique_ptr<BodyWorld>> BodyWorld::create(const BodyWorldContext& context, const PlanetViewSettings& view,
                                                     gameplay::Content content) {
    std::unique_ptr<BodyWorld> world(new BodyWorld);
    auto planet =
        PlanetView::create(context.renderer, context.jobs, context.planetFrames.surface, context.assetDirectory, view);
    if (!planet) return Error{planet.error()};
    world->m_planet = std::move(*planet);

    auto ship = ShipMode::create(context.renderer, context.frames, context.planetFrames, *world->m_planet,
                                 context.input, context.settings, context.assetDirectory);
    if (!ship) return Error{ship.error()};
    world->m_ship = std::move(*ship);
    if (const Status bike = world->m_ship->loadBike(context.assetDirectory); !bike) return Error{bike.error()};

    auto play = PlayView::create(context.input, context.settings, *world->m_planet, context.renderer, context.hud,
                                 std::move(content), context.assetDirectory, context.savePath);
    if (!play) return Error{play.error()};
    world->m_play = std::move(*play);
    world->m_play->session().useShip();
    if (const Status ships = world->m_ship->loadShips(context.assetDirectory, world->m_play->shipModels()); !ships)
        return Error{ships.error()};
    auto place = PlaceView::create(context.renderer, *world->m_planet, context.assetDirectory, context.places,
                                   world->m_ship->shipPosition());
    if (!place) return Error{place.error()};
    world->m_place = std::move(*place);

    std::vector<flight::Hull> hulls = world->m_play->hulls();
    const std::vector<flight::Hull> built = world->m_place->hulls();
    hulls.insert(hulls.end(), built.begin(), built.end());
    world->m_ship->setHulls(std::move(hulls));
    return world;
}

} // namespace exo::game
