void Shoot::makeShots() {
    const dvec3 home = m_planet->sites()[0].direction;
    m_start0 = above(home, 0.0);
    auto camAt = [this](const dvec3& eye, const dvec3& to) { const auto [y, p] = aim(eye, to); look(eye, y, p); };
    auto landmark = [this](const std::string& which) -> std::optional<gameplay::Landmark> {
        for (const auto& m : m_play->session().landmarks())
            if (!m.interactable.empty() && (m.site.find(which) != std::string::npos || m.interactable.find(which) != std::string::npos)) return m;
        std::printf("no landmark %s; have:", which.c_str());
        for (const auto& m : m_play->session().landmarks()) std::printf(" %s/%s", m.site.c_str(), m.interactable.c_str());
        std::printf("\n");
        return std::nullopt;
    };

    m_shots.push_back({.name = "01-landed-hud", .hud = true, .setup = [this, home] { park(home); }});
    m_shots.push_back({.name = "02-ship-on-ground", .setup = [this, home, camAt] {
        park(home);
        const dvec3 ship = m_ship->record().position;
        camAt(above(step(ship, sunBearing(ship) + 0.7, 13.0), 3.0), ship + glm::normalize(ship) * 0.5); }});
    m_shots.push_back({.name = "03-on-foot-by-ship", .hud = true, .setup = [this, home] {
        park(home);
        const dvec3 ship = m_ship->record().position;
        const dvec3 stand = step(ship, sunBearing(ship) + 2.6, 12.0);
        const auto [y, p] = aim(above(stand, 1.7), ship + glm::normalize(ship) * 1.0);
        walker(stand, y, p); }});

    // Scanning: stand by the nearest mineral and hold F until the scan is well on.
    m_shots.push_back({.name = "04-scanning-mineral", .hud = true,
        .setup = [this, home] { park(home); walker(step(home, 0.0, 15.0), 0.0, -0.2); },
        .after = [this] {
            const dvec3 eye = m_planet->position(); const gameplay::Deposit* best = nullptr; dvec3 mark{0};
            for (const auto& d : m_play->session().nearby()) {
                const dvec3 at = d.direction * (radius() + m_planet->surface().elevation(d.direction, 1.0) + 0.4);
                if (glm::distance(at, m_ship->record().position) < 14.0) continue; // the view would be inside the ship
                if (!best || glm::distance(at, eye) < glm::distance(mark, eye)) best = &d, mark = at;
            }
            if (!best) { std::printf("no deposit\n"); return; }
            const dvec3 stand = step(mark, sunBearing(mark) + 3.14, 3.0);
            const auto [y, p] = aim(above(stand, 1.7), mark);
            walker(stand, y, p); },
        .act = [this](u32 i) {
            options.fixedDelta = i < 6 ? 1e-4 : 0.08;
            if (i >= 6) hold(SDL_SCANCODE_F);
            return m_play->session().scanProgress() > 0.55 || i > 40; }});

    int n = 5;
    for (const std::string which : {"bow", "habitat", "core"}) {
        const std::string num = "0" + std::to_string(n++);
        m_shots.push_back({.name = num + "-wreck-" + which, .setup = [this, landmark, camAt, which] {
            if (const auto m = landmark(which)) {
                const dvec3 eye = above(step(m->usePoint, sunBearing(m->usePoint) + 0.8, 38.0), 9.0);
                camAt(eye, m->usePoint + glm::normalize(m->usePoint) * 1.0); } }});
        m_shots.push_back({.name = num + "b-inside-" + which, .hud = true, .setup = [this, landmark, which] {
                if (const auto m = landmark(which)) {
                    park(glm::normalize(step(m->usePoint, sunBearing(m->usePoint), 60.0)));
                    const dvec3 stand = step(m->usePoint, sunBearing(m->usePoint) + 0.8, 5.0);
                    const auto [y, p] = aim(above(stand, 1.7), m->usePoint);
                    walker(stand, y, p); } },
            .act = [this, which](u32 i) {
                if (which == "core") { options.fixedDelta = i < 4 ? 1e-4 : 0.1; if (i == 4) hold(SDL_SCANCODE_V); return i >= 24; }
                return i >= 7; }});
    }

    m_shots.push_back({.name = "08-herd", .setup = [this, home] { look(above(home, 4.0), 1.2, -0.05); }, .after = [this, camAt] {
        const dvec3 eye = m_planet->position(); const ecosystem::Animal* best = nullptr;
        const auto& species = m_planet->creatures().ecosystem().bestiary().species;
        for (const auto& a : m_planet->creatures().ecosystem().animals())
            if (species[a.species].body != ecosystem::BodyPlan::Grazer) continue;
            else if (!best || glm::distance(a.position, eye) < glm::distance(best->position, eye)) best = &a;
        if (!best) { std::printf("no animals\n"); return; }
        camAt(above(step(best->position, sunBearing(best->position) + 0.9, 11.0), 2.2), best->position + glm::normalize(best->position) * 0.8); }});

    m_shots.push_back({.name = "09-flying-low", .hud = true, .setup = [this, home] {
        flyAt(step(home, 2.0, 1500.0), 45.0, sunBearing(home) + 1.8, -0.02, 90.0); }});
    m_shots.push_back({.name = "10-cockpit", .hud = true, .setup = [this, home] {
        flyAt(step(home, 2.0, 1500.0), 300.0, sunBearing(home) + 1.6, -0.08, 120.0); hold(SDL_SCANCODE_C); }});
    m_shots.push_back({.name = "11-climbing", .hud = true, .setup = [this, home] {
        hold(SDL_SCANCODE_C); flyAt(home, 9000.0, sunBearing(home) + 1.3, 0.15, 600.0); }});
    m_shots.push_back({.name = "12-orbit-ship", .hud = true, .setup = [this, home] {
        flyAt(home, 220000.0, sunBearing(home) + 1.3, -0.25, 2000.0); }});
    m_shots.push_back({.name = "13-planet-from-space", .setup = [this] {
        const dvec3 d = glm::normalize(m_sun + dvec3(0.35, 0.25, -0.2));
        look(d * (radius() * 3.4), 0.0, -1.55); }, .settle = 40});
    m_shots.push_back({.name = "14-horizon-from-space", .setup = [this, home] {
        look(above(home, 420000.0), sunBearing(home) + 1.4, -0.33); }, .settle = 40});

    // Scenery: the best place of each kind on the day side.
    auto biomeWeight = [](const SurfaceSample& s, planet::Biome b) {
        f64 w = 0; for (int i = 0; i < 4; ++i) if (s.biomes[i] == static_cast<u8>(b)) w += s.weights[i]; return w; };
    auto vista = [this](std::string name, std::function<dvec3()> where, f64 height, f64 pitch, f64 turn) {
        m_shots.push_back({.name = std::move(name), .setup = [this, where, height, pitch, turn] {
            const dvec3 d = where(); m_mark = d;
            // Face the highest ground around, mostly side-lit.
            f64 bestYaw = sunBearing(d) + 1.4, best = -1e18;
            for (int k = 0; k < 24; ++k) {
                const f64 y = k * 6.283185307 / 24;
                f64 v = 0; for (f64 r : {150.0, 400.0, 900.0, 2000.0}) v = std::max(v, (groundAt(step(d, y, r)) - groundAt(d)) / r);
                v -= 0.08 * std::max(0.0, std::cos(y - sunBearing(d))); // not into the sun
                if (v > best) best = v, bestYaw = y;
            }
            look(above(d, height), bestYaw + turn, pitch); }, .settle = 40});
    };
    vista("15-mountains", [this] { return find([](const dvec3&, const SurfaceSample& s) { return s.elevation; }, 0.45, 0.9); }, 400.0, -0.08, 0.0);
    vista("16-coast", [this] { return find([this](const dvec3& d, const SurfaceSample& s) {
        const f64 h = s.elevation - m_planet->surface().desc().seaLevel;
        if (h < 3 || h > 25) return -1.0;
        int wet = 0; f64 hill = 0;
        for (int k = 0; k < 8; ++k) {
            if (m_planet->surface().elevation(step(d, k * 0.785, 500.0), 20.0) < m_planet->surface().desc().seaLevel) ++wet;
            hill = std::max(hill, m_planet->surface().elevation(step(d, k * 0.785, 1500.0), 50.0));
        }
        return wet >= 2 && wet <= 5 ? hill + 1.0 : -1.0; }, 0.45, 0.9); }, 60.0, -0.1, 0.9);
    vista("17-forest", [this, biomeWeight] { return find([biomeWeight](const dvec3&, const SurfaceSample& s) {
        return biomeWeight(s, planet::Biome::TemperateForest) + 1e-4 * std::min(glm::length(s.slope) * 1000.0, 300.0); }, 0.45, 0.9); }, 14.0, -0.1, 0.0);
    vista("18-desert", [this, biomeWeight] { return find([biomeWeight](const dvec3&, const SurfaceSample& s) {
        return biomeWeight(s, planet::Biome::Desert) > 0.9 ? std::min(glm::length(s.slope), 0.5) : -1.0; }, 0.45, 0.9); }, 40.0, -0.08, 0.0);
    vista("19-snow", [this, biomeWeight] { return find([biomeWeight](const dvec3&, const SurfaceSample& s) {
        return biomeWeight(s, planet::Biome::Ice) + biomeWeight(s, planet::Biome::Tundra) > 0.8 ? s.elevation : -1.0; }, 0.3, 0.9); }, 120.0, -0.08, 0.0);
    vista("20-sunset", [this] { return find([](const dvec3&, const SurfaceSample& s) { return s.elevation; }, 0.06, 0.14); }, 500.0, -0.04, 0.0);
    vista("21-mountains-high", [this] { return find([](const dvec3&, const SurfaceSample& s) { return s.elevation; }, 0.45, 0.9); }, 2500.0, -0.22, 2.0);

    m_shots.push_back({.name = "22-walking-by-ship", .hud = true, .setup = [this, home] {
        park(home);
        const dvec3 ship = m_ship->record().position;
        const dvec3 stand = step(ship, sunBearing(ship) + 0.5, 13.0);
        const auto [y, p] = aim(above(stand, 1.7), ship + glm::normalize(ship) * 0.5);
        walker(stand, y, p); }});
    auto coast = [this] { return find([this](const dvec3& d, const SurfaceSample& s) {
        const f64 sea = m_planet->surface().desc().seaLevel, h = s.elevation - sea;
        if (h < 2 || h > 12) return -1.0;
        int wet = 0; f64 hill = 0;
        for (int k = 0; k < 8; ++k) {
            if (m_planet->surface().elevation(step(d, k * 0.785, 200.0), 5.0) < sea - 1.0) ++wet;
            hill = std::max(hill, m_planet->surface().elevation(step(d, k * 0.785, 900.0), 20.0));
        }
        return wet >= 2 && wet <= 4 ? hill : -1.0; }, 0.45, 0.9); };
    m_shots.push_back({.name = "23-coast", .setup = [this, coast] {
        const dvec3 d = coast(); f64 yaw = 0, low = 1e18;
        for (int k = 0; k < 24; ++k) { f64 v = 0; for (f64 r : {100.0, 250.0, 500.0}) v += groundAt(step(d, k * 0.2618, r)) - m_planet->surface().desc().seaLevel;
            if (v < low) low = v, yaw = k * 0.2618; }
        look(above(d, 90.0), yaw + 0.5, -0.22); }, .settle = 45});
    m_shots.push_back({.name = "24-rainforest", .setup = [this, biomeWeight] {
        const dvec3 d = find([biomeWeight](const dvec3&, const SurfaceSample& s) { return biomeWeight(s, planet::Biome::Rainforest); }, 0.55, 0.9);
        look(above(d, 6.0), sunBearing(d) + 2.4, -0.08); }, .settle = 60});
    m_shots.push_back({.name = "25-evening", .setup = [this] {
        const dvec3 d = find([](const dvec3&, const SurfaceSample& s) { return s.elevation; }, 0.2, 0.3);
        look(above(d, 2500.0), sunBearing(d) + 1.1, -0.12); }, .settle = 40});

    // The hover bike, owned, beside the parked ship.
    m_shots.push_back({.name = "26-hover-bike", .hud = true, .setup = [this, home] {
        gameplay::GameState state = m_play->session().rules().state();
        state.upgrades.insert("hover_bike");
        m_play->session().adopt(std::move(state));
        park(home); },
        .after = [this] {
            const gameplay::BikeRecord bike = m_ship->bikeRecord();
            if (!bike.placed) { std::printf("no bike\n"); return; }
            const dvec3 stand = step(bike.position, sunBearing(bike.position) + 2.4, 5.0);
            const auto [y, p] = aim(above(stand, 1.7), bike.position);
            walker(stand, y, p); }});

    // The relay station, once the story planet has been left: flying up to it, and docked with its market open.
    auto station = [this, home](f64 back, f64 drop) {
        gameplay::GameState state = m_play->session().rules().state();
        state.flags.insert("next_destination");
        state.cargo["ferrite"] = 30;
        state.debt = 40000;
        m_play->session().adopt(std::move(state));
        freeCam(false);
        const flight::StationSite site = flight::stationAbove(m_planet->surface().desc(), home);
        gameplay::ShipRecord r = m_ship->record();
        r.placed = true; r.landed = false; r.gearDown = false; r.assist = true; r.hull = 1.0; r.throttle = 0.0;
        r.velocity = dvec3(0); r.angularVelocity = dvec3(0); r.orientation = site.orientation;
        r.position = site.berth + site.orientation * dvec3(0.0, -drop, back);
        m_ship->restore(r, r.position, false); };
    m_shots.push_back({.name = "27-station", .hud = true, .setup = [station] { station(260.0, -25.0); }});
    m_shots.push_back({.name = "31-docked", .hud = true, .setup = [station] { station(30.0, 0.0); },
        .act = [this](u32 i) {
            options.fixedDelta = i < 4 ? 1e-4 : 0.1;
            if (i == 4) hold(SDL_SCANCODE_V);
            return i >= 45; }});

    m_shots.push_back({.name = "32-pause-menu", .hud = true, .menu = true, .setup = [this, home] { park(home); }});

    // Half a day later: night at the landing site. It moves the sun, so it stays last.
    m_shots.push_back({.name = "28-night", .setup = [this, home, camAt] {
        m_sky->setTime(m_sky->time() + 0.5 * m_planet->surface().desc().rotationPeriod);
        park(home);
        const dvec3 ship = m_ship->record().position;
        camAt(above(step(ship, sunBearing(ship) + 0.7, 16.0), 2.5), ship + glm::normalize(ship) * 2.5); }});
}
