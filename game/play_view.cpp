#include "play_view.h"

#include <cmath>
#include <imgui.h>

namespace exo::game {
namespace {
constexpr f32 kHighlight = 350.0f;   // cd/m2 on the deposit aimed at: enough to read in daylight
constexpr f64 kFlash = 1.6;          // seconds from one flash of a beacon lamp to the next
constexpr f32 kLampCandela = 1.2e6f; // the suit's lamp
constexpr f64 kLampReach = 2.0;      // metres beyond a hull's walls at which it still counts as inside
constexpr f64 kTrailStart = 0.6;     // share of the way from the landing area to the Bow that is past the herd
} // namespace

Result<std::unique_ptr<PlayView>> PlayView::create(Input& input, const Config& settings, PlanetView& planet,
                                                   render::Renderer& renderer, Hud& hud, gameplay::Content content,
                                                   const std::string& assetDirectory, const std::string& savePath) {
    Config defaults;
    for (const auto& [action, keys] :
         std::initializer_list<std::pair<const char*, const char*>>{{"foot.scan", "key:F, mouse:1, pad:2"},
                                                                    {"foot.collect", "key:R, pad:0"},
                                                                    {"foot.repair", "key:T, pad:3"},
                                                                    {"foot.use", "key:V, pad:10"},
                                                                    {"foot.save", "key:F6"},
                                                                    {"foot.load", "key:F9"},
                                                                    {"ui.choice1", "key:1"},
                                                                    {"ui.choice2", "key:2"},
                                                                    {"ui.choice3", "key:3"},
                                                                    {"ui.choice4", "key:4"},
                                                                    {"ui.choice5", "key:5"},
                                                                    {"ui.choice6", "key:6"},
                                                                    {"ui.choice7", "key:7"},
                                                                    {"ui.choice8", "key:8"},
                                                                    {"ui.choice9", "key:9"},
                                                                    {"ui.help", "key:H"}})
        defaults.set(std::string("bindings.") + action, keys);
    input.loadBindings(defaults);
    input.loadBindings(settings);

    std::unique_ptr<PlayView> view(new PlayView(planet, renderer, hud, std::move(content)));
    view->m_session = std::make_unique<gameplay::Session>(view->m_content, planet.surface(),
                                                          planet::kEarthlikeGeneratorVersion, savePath);
    auto wrecks = WreckView::create(renderer, assetDirectory, view->m_content, planet.sites(),
                                    planet.surface().desc().radius);
    if (!wrecks) return Error{wrecks.error()};
    view->m_wrecks = std::move(*wrecks);
    for (const auto& [prop, name, highlight] :
         {std::tuple{&view->m_deposits, "deposits", kHighlight}, {&view->m_warden, "warden", 0.0f},
          {&view->m_crate, "crate", 0.0f}, {&view->m_mast, "mast", 0.0f},
          {&view->m_scanner, "scanner", 0.0f}}) {
        auto made = PropModel::create(renderer, assetDirectory, name, highlight);
        if (!made) return Error{made.error()};
        *prop = std::move(*made);
    }
    // The station hangs over the landing area. Only the home planet has one, and only it has story sites.
    if (!planet.sites().empty()) {
        auto station = StationView::create(renderer, assetDirectory,
                                           flight::stationAbove(planet.surface().desc(),
                                                                planet.sites().front().direction));
        if (!station) return Error{station.error()};
        view->m_station = std::move(*station);
    }
    view->m_session->setWorld(planet.world());
    view->m_session->setLandmarks(view->m_wrecks->landmarks());
    view->m_session->setWardens(view->m_wrecks->guardPosts(), view->m_wrecks->occluders());
    if (!planet.sites().empty()) {
        const planet::PlacedSite& home = planet.sites().front();
        view->m_session->setHome(home.direction * (planet.surface().desc().radius + home.elevation));
    }
    // A herd grazes on the way to the Bow, and its trail leads there.
    const planet::PlacedSite *landing = nullptr, *bow = nullptr;
    for (const planet::PlacedSite& site : planet.sites()) {
        if (site.id == "landing") landing = &site;
        if (site.id == "bow") bow = &site;
    }
    if (landing && bow)
        (void)planet.creatures().ecosystem().addTrail(
            "grazer", glm::normalize(glm::mix(landing->direction, bow->direction, kTrailStart)), bow->direction);
    return view;
}

void PlayView::update(const Input& input, f64 delta, ShipMode& ship) {
    m_onFoot = ship.onFoot() && !ship.freeCamera();
    for (const gameplay::ShipEvent event : ship.takeEvents()) m_session->shipEvent(event);
    ship.setEngineCore(m_session->rules().state().upgrades.contains("engine_core"));
    ship.setBikeOwned(m_session->rules().state().upgrades.contains("hover_bike"));
    if (const gameplay::ShipType* type = m_session->rules().shipType())
        ship.setShipType(type->model, {type->speed * m_session->rules().crewSpeed(), type->armour});
    ship.setStation(m_station ? std::optional(m_station->site()) : std::nullopt, m_session->rules().stationOpen());
    m_session->reportShip(ship.record());
    m_session->reportBike(ship.bikeRecord());
    gameplay::PlayerView view{m_planet.position(), m_planet.viewDirection(),
                              m_planet.yaw(), m_planet.pitch(), !ship.flying(), ship.onFoot() && !ship.freeCamera(),
                              ship.flying(), ship.docked()};
    // The camera trails the bike, but the player is in the saddle.
    if (ship.riding() && !ship.freeCamera()) {
        view.position = ship.riderEye();
        view.forward = ship.bikeFacing();
    }
    std::optional<gameplay::ScanTarget> creature;
    const ecosystem::Ecosystem& animals = m_planet.creatures().ecosystem();
    ecosystem::Sighting seen;
    // Holding on to the animal being scanned, so that another crossing it does not start the scan again.
    const u64 scanning = m_session->scanProgress() > 0.0 && m_session->creature() ? m_session->creature()->instance : 0;
    if (animals.spot(view.position, view.forward, m_session->creatureRange(),
                     std::acos(gameplay::Session::kAimCosine), seen, scanning))
        creature = {animals.bestiary().species[seen.species].name, seen.instance, seen.distance, seen.direction};
    gameplay::PlayerButtons buttons;
    if (!ship.flying() && !ship.riding()) // both hands on the bike
        buttons = {input.down("foot.scan"), input.pressed("foot.collect"), input.pressed("foot.repair"),
                   input.pressed("foot.use")};
    m_session->update(view, buttons, delta, creature);
    m_time += delta;
    const auto& wardens = m_session->wardens().all();
    const bool alarmed = std::any_of(wardens.begin(), wardens.end(), [](const gameplay::Warden& w) {
        return w.sees || w.mode == gameplay::Warden::Mode::Chasing;
    });
    m_alarm |= alarmed && !std::exchange(m_alarmed, alarmed);
    m_alarmed = alarmed;
    if (input.pressed("ui.help")) m_hud.toggleHelp();
    // The offer on screen, answered by number. The first one, if there are several. With none, the numbers are for
    // the factions' services.
    bool offered = false;
    for (const auto& [id, choice] : m_content.choices) {
        if (!m_session->rules().state().offered.contains(id)) continue;
        offered = true;
        for (size_t i = 0; i < choice.options.size() && i < 3; ++i)
            if (input.pressed("ui.choice" + std::to_string(i + 1))) {
                m_session->choose(id, choice.options[i].id);
                break;
            }
        break;
    }
    const size_t owned = m_session->rules().state().ownedShips.size();
    if (!offered && !ship.freeCamera())
        for (size_t i = 0; i < 9; ++i) // as many as there are number keys
            if (input.pressed("ui.choice" + std::to_string(i + 1))) m_session->buy(i);
    if (m_session->rules().state().ownedShips.size() > owned) ship.repair(); // a ship just bought is a whole one
    // The session reports failures on screen itself.
    if (input.pressed("foot.save") || std::exchange(m_save, false)) (void)m_session->save();
    bool load = input.pressed("foot.load") || std::exchange(m_load, false);
    if (load)
        if (const auto body = m_session->savedBody(); body && *body != m_session->rules().state().body) {
            m_elsewhere = *body;
            load = false;
        }
    if (load)
        if (auto loaded = m_session->load()) {
            m_planet.setPose(loaded->position, loaded->yaw, loaded->pitch);
            ship.restore(m_session->rules().state().ship, m_planet.position(), loaded->onFoot);
            ship.restoreBike(m_session->rules().state().bike);
            if (const f64 time = m_session->rules().state().skyTime; time >= 0.0) m_loadedSkyTime = time;
        }
}

void PlayView::renderHands(render::RenderScene& scene, u32 viewportHeight, f64 delta) {
    const bool scanning = m_session->scanProgress() > 0.0;
    m_raised += ((scanning ? 1.0 : 0.0) - m_raised) * (1.0 - std::exp(-10.0 * delta));
    // Where it sits in the view, in the camera's own metres: lower and further out while resting.
    const dvec3 at = glm::mix(dvec3(0.18, -0.29, -0.55), dvec3(0.13, -0.2, -0.48), m_raised);
    const dquat& look = scene.camera.orientation;
    m_scanner->draw(scene, scanning ? "scanning" : "idle", scene.camera.position + look * at, quat(look),
                    viewportHeight);
}

void PlayView::render(render::RenderScene& scene, u32 viewportHeight) {
    m_camera = scene.camera;
    m_wrecks->render(scene, viewportHeight);
    // The suit's lamp comes on by itself where the player could not see: at night, and in or beside a wreck. It is
    // bright because it has to show against an exposure set for daylight.
    if (m_onFoot) {
        const dvec3 eye = scene.camera.position;
        bool dark = glm::dot(dvec3(scene.sunDirection), glm::normalize(eye)) < 0.05;
        for (const gameplay::Occluder& o : m_wrecks->occluders()) {
            const dvec3 up = glm::normalize(o.base), from = eye - o.base;
            const f64 height = glm::dot(from, up);
            dark = dark || (glm::length(from - up * height) < o.radius + kLampReach && height < o.height);
        }
        if (dark) scene.lamp = kLampCandela;
    }
    if (m_station) m_station->render(scene, viewportHeight);
    const PlanetDesc& planet = m_planet.surface().desc();
    const auto ground = [&](const dvec3& direction) {
        return direction * (planet.radius + m_planet.surface().elevation(direction, 1.0));
    };
    // A distress mast beside each wreck, flashing until what the wreck holds has been taken.
    const gameplay::GameState& state = m_session->rules().state();
    const bool flash = std::fmod(m_time, kFlash) < 0.5 * kFlash;
    for (const WreckView::Place& place : m_wrecks->places()) {
        bool searched = true;
        for (const gameplay::Landmark& l : m_session->landmarks())
            if (l.site == place.site && !l.interactable.empty()) searched &= state.used.contains(l.interactable);
        const dvec3 foot = ground(glm::normalize(place.mast));
        m_mast->draw(scene, !searched && flash ? "lit" : "dark", foot, standingAt(foot, 0.0), viewportHeight);
    }
    // The crate a salvage job is after, on the wreck's floor beside what was there to begin with.
    if (const gameplay::Job* job = m_session->rules().job();
        job && job->goal == gameplay::Job::Goal::Salvage && state.jobProgress < job->count)
        for (const WreckView::Place& place : m_wrecks->places())
            if (place.site == job->target && place.crate)
                m_crate->draw(scene, "crate", place.crate->position, place.crate->orientation, viewportHeight);
    for (const gameplay::Warden& w : m_session->wardens().all()) {
        const dvec3 up = glm::normalize(w.position);
        const TangentFrame here = tangentFrame(up);
        const f64 heading = std::atan2(glm::dot(w.facing, here.east), glm::dot(w.facing, here.north));
        // Each bobs on its thrusters out of step with the others.
        const f64 bob = 0.07 * std::sin(2.3 * m_time + glm::dot(w.post, dvec3(0.7, 1.3, 0.9)));
        const bool alert = w.sees || w.mode == gameplay::Warden::Mode::Chasing;
        m_warden->draw(scene, alert ? "alert" : "calm", w.position + up * bob, standingAt(w.position, heading),
                       viewportHeight);
    }
    const gameplay::Deposit* target = m_session->target();
    for (const gameplay::Deposit& d : m_session->nearby())
        m_deposits->draw(scene, d.scannable, ground(d.direction),
                         standingAt(d.direction, static_cast<f64>(d.id % 628) / 100.0), viewportHeight,
                         target && d.id == target->id);
}

void PlayView::drawHud(const ShipMode& ship, f64 delta) {
    const gameplay::Rules& rules = m_session->rules();
    const gameplay::GameState& state = rules.state();
    HudData data;
    data.ship = ship.readout();
    for (const auto& o : m_content.objectives) {
        if (!rules.isOpen(o)) continue;
        std::string hint = o.hint;
        // What a repair the objective waits for still needs.
        for (const gameplay::Task& t : o.tasks) {
            if (t.type != gameplay::Task::Type::Upgrade || state.upgrades.contains(t.subject)) continue;
            for (const auto& [id, recipe] : m_content.recipes) {
                if (std::none_of(recipe.effects.begin(), recipe.effects.end(), [&](const gameplay::Effect& e) {
                        return e.type == gameplay::Effect::Type::Upgrade && e.subject == t.subject;
                    }))
                    continue;
                for (const gameplay::Effect& e : recipe.cost)
                    hint += "\n" + m_content.items.at(e.subject).name + "  " +
                            std::to_string(std::min(rules.count(e.subject), e.amount)) + " / " + std::to_string(e.amount);
            }
        }
        data.objectives.push_back({o.title, hint});
    }
    if (const std::string job = rules.jobText(); !job.empty()) data.objectives.push_back({"Job", job});
    if (const std::string c = rules.contractText(); !c.empty()) data.objectives.push_back({"Contract", c});
    const dvec3 eye = m_planet.position();
    // The first screen says one thing at a time: the wrecks are marked once a working scanner has picked them up, and
    // money, cargo and factions show once there is something to say about them.
    const bool scanner = state.upgrades.contains("scanner_repaired");
    for (const gameplay::Landmark& l : m_session->landmarks()) {
        if (!scanner || l.interactable.empty() || state.used.contains(l.interactable)) continue;
        for (const gameplay::Site& site : m_content.sites)
            if (site.id == l.site)
                data.markers.push_back(
                    {site.name, l.usePoint + glm::normalize(l.usePoint) * 6.0, glm::distance(eye, l.usePoint), false});
    }
    // Where the job's wreck is, if nothing else marks it.
    if (const gameplay::Job* job = rules.job();
        job && job->goal == gameplay::Job::Goal::Salvage && state.jobProgress < job->count)
        for (const gameplay::Landmark& l : m_session->landmarks())
            if (l.site == job->target && !l.interactable.empty() && state.used.contains(l.interactable))
                for (const gameplay::Site& site : m_content.sites)
                    if (site.id == l.site)
                        data.markers.push_back({"Job: " + site.name, l.usePoint + glm::normalize(l.usePoint) * 6.0,
                                                glm::distance(eye, l.usePoint), false});
    if ((data.ship.onFoot || data.ship.freeCamera) && !data.ship.destroyed)
        data.markers.push_back({"Ship", data.ship.position, glm::distance(eye, data.ship.position), true});
    for (const auto& [id, choice] : m_content.choices) {
        if (!state.offered.contains(id)) continue;
        data.offer = choice.prompt;
        for (const gameplay::ChoiceOption& option : choice.options) data.options.push_back(option.label);
        break;
    }
    if (data.ship.hasBike && !data.ship.riding && glm::distance(eye, data.ship.bikePosition) > 12.0)
        data.markers.push_back(
            {"Hover bike", data.ship.bikePosition, glm::distance(eye, data.ship.bikePosition), true});
    if (data.options.empty() && !data.ship.freeCamera)
        for (const gameplay::Offer& o : m_session->services()) {
            data.services.push_back({o.id, o.text, o.refusal});
            if (o.id.starts_with("station:")) data.station = m_content.station.name;
        }
    // What the prompt offers is only done on foot: in the pilot's seat or the saddle those keys do nothing.
    if ((data.ship.onFoot && !data.ship.riding) || data.ship.freeCamera) data.prompt = m_session->prompt();
    if (m_station) {
        const std::string& name = m_content.station.name;
        const flight::StationSite& site = m_station->site();
        // Marked from space, and from the ground once it has work for the player.
        const PlanetDesc& planet = m_planet.surface().desc();
        const bool inSpace = glm::length(eye) > planet.radius + planet.atmosphereHeight;
        if (!data.ship.docked && (inSpace || rules.stationOpen()))
            data.markers.push_back({name, site.berth, glm::distance(eye, site.berth), false});
        std::string line;
        if (data.ship.docked) line = "[V] cast off";
        if (data.ship.canDock) line = "[V] dock at " + name;
        if (data.ship.berthClosed) line = rules.stationRefusal();
        if (!line.empty()) data.prompt += (data.prompt.empty() ? "" : "\n") + line;
        if (data.ship.docked) data.servicesTitle = name;
    }
    // Before the story gets going, a list in which nothing can be had is not worth showing.
    if (!scanner && !data.ship.docked &&
        std::all_of(data.services.begin(), data.services.end(), [](const HudService& o) { return !o.refusal.empty(); }))
        data.services.clear();
    data.scanProgress = m_session->scanProgress();
    for (const gameplay::Session::RadioCall& call : m_session->calls())
        data.calls.emplace_back(call.speaker, call.text);
    data.callCount = m_session->callCount();
    data.accounts = scanner || state.credits > 0 || !state.cargo.empty();
    data.messages.assign(m_session->messages().begin(), m_session->messages().end());
    data.messageCount = m_session->messageCount();
    data.wanted = m_session->wantedLine();
    data.heat = state.heat.level;
    data.maxHeat = static_cast<i64>(m_content.heat.size());
    if (scanner || state.heat.level > 0) data.standings = m_session->factionLines();
    data.credits = state.credits;
    data.debt = state.debt;
    data.cargo = rules.cargoUsed();
    data.capacity = rules.cargoCapacity();
    for (const auto& [id, n] : state.cargo)
        data.cargoItems.push_back(m_content.items.at(id).name + " x" + std::to_string(n));
    m_hud.draw(data, m_camera, delta);
}

void PlayView::drawUi() {
    const gameplay::Rules& rules = m_session->rules();
    const gameplay::GameState& state = rules.state();
    const ImVec2 screen = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({screen.x - 10, 10}, ImGuiCond_FirstUseEver, {1, 0});
    ImGui::SetNextWindowSize({380, 0}, ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Mission")) {
        for (const auto& o : m_content.objectives) {
            if (!rules.isOpen(o)) continue;
            ImGui::TextUnformatted(o.title.c_str());
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.7f, 0.7f, 0.7f, 1.0f));
            ImGui::TextWrapped("%s", o.hint.c_str());
            ImGui::PopStyleColor();
        }
        if (const std::string wanted = m_session->wantedLine(); !wanted.empty())
            ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.3f, 1.0f), "%s", wanted.c_str());
        for (const std::string& line : m_session->factionLines()) ImGui::TextUnformatted(line.c_str());
        ImGui::Separator();
        // Which way to each place still to visit, seen from where the player looks.
        const dvec3 eye = m_planet.position();
        const TangentFrame here = tangentFrame(glm::normalize(eye));
        for (const gameplay::Landmark& l : m_session->landmarks()) {
            if (l.interactable.empty() || state.used.contains(l.interactable)) continue;
            const dvec3 to = l.usePoint - eye;
            const f64 bearing = std::atan2(glm::dot(to, here.east), glm::dot(to, here.north));
            const f64 turn = std::remainder(bearing - m_planet.yaw(), 6.283185307179586) * 57.29577951308232;
            for (const gameplay::Site& site : m_content.sites)
                if (site.id == l.site)
                    ImGui::Text("%s: %.0f m, %.0f deg %s", site.name.c_str(), glm::length(to), std::abs(turn),
                                turn < 0.0 ? "left" : "right");
        }
        for (const auto& [id, choice] : m_content.choices) {
            if (!state.offered.contains(id)) continue;
            ImGui::Separator();
            ImGui::TextWrapped("%s", choice.prompt.c_str());
            for (const gameplay::ChoiceOption& option : choice.options)
                if (ImGui::Button(option.label.c_str())) {
                    m_session->choose(id, option.id);
                    break; // the offer is gone
                }
        }
        ImGui::Separator();
        ImGui::Text("Credits %lld   Debt %lld", static_cast<long long>(state.credits),
                    static_cast<long long>(state.debt));
        ImGui::Text("Cargo %lld of %lld", static_cast<long long>(rules.cargoUsed()),
                    static_cast<long long>(rules.cargoCapacity()));
        for (const auto& [id, n] : state.cargo)
            ImGui::Text("  %s x%lld", m_content.items.at(id).name.c_str(), static_cast<long long>(n));
        ImGui::Separator();
        const std::string prompt = m_session->prompt();
        if (!prompt.empty()) ImGui::TextUnformatted(prompt.c_str());
        if (m_session->scanProgress() > 0.0)
            ImGui::ProgressBar(static_cast<float>(m_session->scanProgress()), {-1, 0}, "scanning");
        for (const std::string& message : m_session->messages()) ImGui::TextWrapped("%s", message.c_str());
        ImGui::Separator();
        m_save |= ImGui::Button("Save (F6)");
        ImGui::SameLine();
        m_load |= ImGui::Button("Load (F9)");
    }
    ImGui::End();
}

} // namespace exo::game
