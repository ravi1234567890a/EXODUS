#include "play_view.h"

#include <cmath>
#include <imgui.h>

namespace exo::game {
namespace {
// Stored in saves. To be replaced by the planet code's own number once it has one.
constexpr u32 kPlanetVersion = 1;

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
                                                   const std::string& dataDirectory, const std::string& savePath) {
    auto content = gameplay::Content::load(dataDirectory);
    if (!content) return Error{content.error()};
    Config defaults;
    for (const auto& [action, keys] :
         std::initializer_list<std::pair<const char*, const char*>>{{"foot.scan", "key:F, mouse:1, pad:2"},
                                                                    {"foot.collect", "key:R, pad:0"},
                                                                    {"foot.repair", "key:T, pad:3"},
                                                                    {"foot.save", "key:F6"},
                                                                    {"foot.load", "key:F9"}})
        defaults.set(std::string("bindings.") + action, keys);
    input.loadBindings(defaults);
    input.loadBindings(settings);

    std::unique_ptr<PlayView> view(new PlayView(planet, std::move(*content)));
    view->m_session = std::make_unique<gameplay::Session>(view->m_content, planet.surface(), kPlanetVersion, savePath);
    return view;
}

void PlayView::update(const Input& input, f64 delta, ShipMode& ship) {
    for (const flight::ShipEvent& event : ship.takeEvents()) m_session->shipEvent(toGameplay(event.type));
    m_session->reportShip(ship.record());
    const gameplay::PlayerView view{m_planet.position(), m_planet.viewDirection(), m_planet.yaw(), m_planet.pitch()};
    std::optional<gameplay::ScanTarget> creature;
    const ecosystem::Ecosystem& animals = m_planet.creatures().ecosystem();
    ecosystem::Sighting seen;
    if (animals.spot(view.position, view.forward, m_session->creatureRange(),
                     std::acos(gameplay::Session::kAimCosine), seen))
        creature = {animals.bestiary().species[seen.species].name, seen.instance, seen.distance, seen.direction};
    gameplay::PlayerButtons buttons;
    if (!ship.flying())
        buttons = {input.down("foot.scan"), input.pressed("foot.collect"), input.pressed("foot.repair")};
    m_session->update(view, buttons, delta, creature);
    // The session reports failures on screen itself.
    if (input.pressed("foot.save") || std::exchange(m_save, false)) (void)m_session->save();
    if (input.pressed("foot.load") || std::exchange(m_load, false))
        if (auto loaded = m_session->load()) {
            m_planet.setPose(loaded->position, loaded->yaw, loaded->pitch);
            ship.restore(m_session->rules().state().ship, m_planet.position());
        }
}

void PlayView::drawMarkers(render::RenderScene& scene) const {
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
