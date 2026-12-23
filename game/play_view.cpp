#include "play_view.h"

#include <cmath>
#include <imgui.h>

namespace exo::game {
namespace {
constexpr f64 kBeaconHeight = 300.0; // metres: how tall the line over an unvisited site is
constexpr f64 kTrailStart = 0.6;     // share of the way from the landing area to the Bow that is past the herd

gameplay::ShipEvent toGameplay(flight::ShipEventType type) {
    switch (type) {
    case flight::ShipEventType::EnteredAtmosphere: return gameplay::ShipEvent::EnteredAtmosphere;
    case flight::ShipEventType::ReachedOrbit: return gameplay::ShipEvent::ReachedOrbit;
    case flight::ShipEventType::Landed: return gameplay::ShipEvent::Landed;
    case flight::ShipEventType::TookOff: return gameplay::ShipEvent::TookOff;
    case flight::ShipEventType::HardImpact: return gameplay::ShipEvent::HardImpact;
    case flight::ShipEventType::Destroyed: break;
    }
    return gameplay::ShipEvent::Destroyed;
}
} // namespace

Result<std::unique_ptr<PlayView>> PlayView::create(Input& input, const Config& settings, PlanetView& planet,
                                                   render::Renderer& renderer, gameplay::Content content,
                                                   const std::string& assetDirectory, const std::string& savePath) {
    Config defaults;
    for (const auto& [action, keys] :
         std::initializer_list<std::pair<const char*, const char*>>{{"foot.scan", "key:F, mouse:1, pad:2"},
                                                                    {"foot.collect", "key:R, pad:0"},
                                                                    {"foot.repair", "key:T, pad:3"},
                                                                    {"foot.use", "key:V, pad:10"},
                                                                    {"foot.save", "key:F6"},
                                                                    {"foot.load", "key:F9"}})
        defaults.set(std::string("bindings.") + action, keys);
    input.loadBindings(defaults);
    input.loadBindings(settings);

    std::unique_ptr<PlayView> view(new PlayView(planet, std::move(content)));
    view->m_session = std::make_unique<gameplay::Session>(view->m_content, planet.surface(),
                                                          planet::kEarthlikeGeneratorVersion, savePath);
    auto wrecks = WreckView::create(renderer, assetDirectory, view->m_content, planet.sites(),
                                    planet.surface().desc().radius);
    if (!wrecks) return Error{wrecks.error()};
    view->m_wrecks = std::move(*wrecks);
    view->m_session->setLandmarks(view->m_wrecks->landmarks());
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
    for (const flight::ShipEvent& event : ship.takeEvents()) m_session->shipEvent(toGameplay(event.type));
    ship.setEngineCore(m_session->rules().state().upgrades.contains("engine_core"));
    m_session->reportShip(ship.record());
    const gameplay::PlayerView view{m_planet.position(), m_planet.viewDirection(), m_planet.yaw(), m_planet.pitch()};
    std::optional<gameplay::ScanTarget> creature;
    const ecosystem::Ecosystem& animals = m_planet.creatures().ecosystem();
    ecosystem::Sighting seen;
    // Holding on to the animal being scanned, so that another crossing it does not start the scan again.
    const u64 scanning = m_session->scanProgress() > 0.0 && m_session->creature() ? m_session->creature()->instance : 0;
    if (animals.spot(view.position, view.forward, m_session->creatureRange(),
                     std::acos(gameplay::Session::kAimCosine), seen, scanning))
        creature = {animals.bestiary().species[seen.species].name, seen.instance, seen.distance, seen.direction};
    gameplay::PlayerButtons buttons;
    if (!ship.flying())
        buttons = {input.down("foot.scan"), input.pressed("foot.collect"), input.pressed("foot.repair"),
                   input.pressed("foot.use")};
    m_session->update(view, buttons, delta, creature);
    // The session reports failures on screen itself.
    if (input.pressed("foot.save") || std::exchange(m_save, false)) (void)m_session->save();
    if (input.pressed("foot.load") || std::exchange(m_load, false))
        if (auto loaded = m_session->load()) {
            m_planet.setPose(loaded->position, loaded->yaw, loaded->pitch);
            ship.restore(m_session->rules().state().ship, m_planet.position());
        }
}

void PlayView::render(render::RenderScene& scene, u32 viewportHeight) const {
    m_wrecks->render(scene, viewportHeight);
    for (const gameplay::Landmark& l : m_session->landmarks()) {
        if (l.interactable.empty() || m_session->rules().state().used.contains(l.interactable)) continue;
        const dvec3 up = glm::normalize(l.usePoint);
        scene.debugLine(l.usePoint + up * 30.0, l.usePoint + up * kBeaconHeight, vec4(1.0f, 0.8f, 0.2f, 1.0f));
    }
    const gameplay::Deposit* target = m_session->target();
    const PlanetDesc& planet = m_planet.surface().desc();
    for (const gameplay::Deposit& d : m_session->nearby()) {
        const vec4 colour = &d == target               ? vec4(1.0f, 1.0f, 1.0f, 1.0f)
                            : d.scannable == "ferrite" ? vec4(1.0f, 0.35f, 0.1f, 1.0f)
                                                       : vec4(0.2f, 0.8f, 1.0f, 1.0f);
        const dvec3 foot = d.direction * (planet.radius + m_planet.surface().elevation(d.direction, 1.0));
        scene.debugLine(foot, foot + d.direction * 3.0, colour);
        const TangentFrame t = tangentFrame(d.direction);
        const dvec3 middle = foot + d.direction * 0.5;
        scene.debugLine(middle - t.east * 0.6, middle + t.east * 0.6, colour);
        scene.debugLine(middle - t.north * 0.6, middle + t.north * 0.6, colour);
    }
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
                    static_cast<long long>(m_content.tuning.cargoCapacity));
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
