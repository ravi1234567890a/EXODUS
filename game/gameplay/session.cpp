#include "gameplay/session.h"

#include <cmath>
#include <format>

namespace exo::gameplay {
namespace {
constexpr f64 kRefreshAfter = 40.0; // metres of travel before looking for deposits again
constexpr f64 kRefreshHeight = 600.0;
constexpr f64 kMarkerHeight = 0.5;
constexpr size_t kNone = ~size_t{0};
constexpr const char* kStandingNames[] = {"Hunted", "Distrusted", "Neutral", "Trusted", "Family"};
} // namespace

Session::Session(const Content& content, const PlanetSurface& surface, u32 generatorVersion, std::string savePath)
    : m_content(content), m_surface(surface), m_generator(generatorVersion), m_savePath(std::move(savePath)) {
    newGame();
}

void Session::newGame() {
    m_rules.newGame(m_surface.desc().seed.value, m_generator);
    m_nearby.clear();
    m_points.clear();
    m_messages.clear();
    m_calls.clear();
    m_creature.reset();
    m_wreck.reset();
    m_usable = kNone;
    m_scannedAround = dvec3(0.0);
    m_target = kNone;
    m_progress = 0.0;
    m_cameraLands = true;
    m_inOrbit = false;
    m_docked = false;
    m_wardens.reset();
    report();
}

void Session::adopt(GameState state) {
    m_state = std::move(state);
    m_rules.resume();
    (void)m_rules.takeNotices(); // none of it is news
    m_messages.clear();          // nor is what this world's own new game said before the old one was brought to it
    m_heard.clear();
    m_calls.clear();
    m_wardens.reset();
    m_inOrbit = false;
    m_nearby.clear();
    m_points.clear();
    m_scannedAround = dvec3(0.0);
    m_target = kNone;
    report();
}

std::optional<std::string> Session::savedBody() const {
    auto loaded = loadGame(m_savePath);
    if (!loaded) return std::nullopt;
    return loaded->state.body;
}

void Session::shipEvent(ShipEvent event) {
    m_cameraLands = false;
    if (event == ShipEvent::ReachedOrbit) m_inOrbit = true;
    if (event == ShipEvent::EnteredAtmosphere || event == ShipEvent::Destroyed) m_inOrbit = false;
    m_rules.shipEvent(event);
    report();
}

void Session::update(const PlayerView& view, const PlayerButtons& buttons, f64 seconds,
                     const std::optional<ScanTarget>& creature) {
    m_rules.advance(seconds);
    m_state.player = {view.onFoot, view.position, view.yaw, view.pitch};
    m_docked = view.flying && view.docked;
    if (!m_docked) m_rules.closeShipyard();
    refreshNearby(view.position);

    const f64 radius = glm::length(view.position);
    if (m_cameraLands && !m_state.completed.contains("go_to_ground") &&
        radius - m_surface.desc().radius - m_surface.elevation(view.position / radius, 1.0) < kLandedHeight)
        m_rules.shipEvent(ShipEvent::Landed);

    findTarget(view);
    // An animal in front of a rock is what the player means.
    m_creature.reset();
    if (creature) {
        const auto found = m_content.scannables.find(creature->scannable);
        if (found != m_content.scannables.end() && creature->distance <= m_rules.scanRange(found->second) &&
            (!target() || creature->distance < m_targetDistance)) {
            m_creature = creature;
            m_target = kNone;
        }
    }
    // What is in reach to use, and failing anything nearer, a landmark to scan.
    m_usable = kNone;
    m_crate = false;
    m_wreck.reset();
    const dvec3 forward = glm::normalize(view.forward);
    for (size_t i = 0; i < m_landmarks.size(); ++i) {
        const Landmark& l = m_landmarks[i];
        const dvec3 toUse = l.usePoint - view.position;
        const f64 reach = glm::length(toUse);
        if (!l.interactable.empty() && reach <= kReach && m_rules.canUse(l.interactable) &&
            (reach < 0.01 || glm::dot(toUse / reach, forward) > kUseAimCosine))
            m_usable = i;
        // A salvage job's crate is beside the wreck's own interactable, used or not.
        if (const Job* j = m_rules.job(); j && j->goal == Job::Goal::Salvage && l.site == j->target &&
                                          m_state.jobProgress < j->count && !l.interactable.empty() &&
                                          reach <= kReach)
            m_crate = true;
        const auto found = m_content.scannables.find(l.scannable);
        const dvec3 to = l.scanPoint - view.position;
        const f64 distance = glm::length(to);
        if (!m_creature && !target() && found != m_content.scannables.end() && distance > 0.01 &&
            distance <= m_rules.scanRange(found->second) && glm::dot(to / distance, forward) > kAimCosine)
            m_wreck = ScanTarget{l.scannable, l.instance, distance, glm::normalize(l.scanPoint)};
    }
    if (buttons.use && m_crate && !usable()) {
        m_rules.pullCrate();
        m_crate = false;
    }
    if (buttons.use)
        if (const Landmark* l = usable()) {
            m_rules.use(l->interactable);
            m_usable = kNone;
        }
    m_progress = 0.0;
    const Deposit* aimed = target();
    if (const auto& sighted = m_creature ? m_creature : m_wreck; sighted && buttons.scan) {
        m_progress = m_rules.scan(*sighted, seconds);
    } else if (aimed && buttons.scan) {
        m_progress = m_rules.scan({aimed->scannable, aimed->id, m_targetDistance, aimed->direction}, seconds);
    } else {
        m_rules.stopScan();
    }
    if (buttons.collect && canCollect() && m_rules.collect(aimed->id, aimed->scannable)) {
        m_points.erase(m_points.begin() + static_cast<std::ptrdiff_t>(m_target));
        m_nearby.erase(m_nearby.begin() + static_cast<std::ptrdiff_t>(m_target));
        m_target = kNone;
    }
    m_wardens.update(m_rules, view.position, view.exposed, m_inOrbit, seconds, view.flying);
    if (view.onFoot && atShip()) m_rules.reportAtShip();
    if (buttons.repair && atShip())
        if (const std::string recipe = firstCraftable(); !recipe.empty()) m_rules.craft(recipe);
    report();
}

void Session::refreshNearby(const dvec3& position) {
    const PlanetDesc& planet = m_surface.desc();
    const f64 radius = glm::length(position);
    if (radius - planet.radius > planet.maxElevation + kRefreshHeight) return;
    const dvec3 direction = position / radius;
    if (radius - planet.radius - m_surface.elevation(direction, 100.0) > kRefreshHeight) return;
    if (m_scannedAround != dvec3(0.0) && glm::length(direction - m_scannedAround) * planet.radius < kRefreshAfter)
        return;
    m_scannedAround = direction;
    m_nearby = depositsNear(m_surface, m_content, direction, kSeeDistance, m_world);
    std::erase_if(m_nearby, [&](const Deposit& d) { return m_state.collected.contains(d.id); });
    m_points.clear();
    for (const Deposit& d : m_nearby)
        m_points.push_back(d.direction * (planet.radius + m_surface.elevation(d.direction, 1.0) + kMarkerHeight));
    m_target = kNone;
}

void Session::findTarget(const PlayerView& view) {
    m_target = kNone;
    f64 best = kAimCosine;
    const dvec3 forward = glm::normalize(view.forward);
    for (size_t i = 0; i < m_nearby.size(); ++i) {
        const dvec3 to = m_points[i] - view.position;
        const f64 distance = glm::length(to);
        const f64 range = m_rules.scanRange(m_content.scannables.at(m_nearby[i].scannable));
        const f64 aim = distance > 0.01 ? glm::dot(to / distance, forward) : 1.0;
        if (distance <= range && aim > best) best = aim, m_target = i, m_targetDistance = distance;
    }
}

f64 Session::creatureRange() const {
    f64 range = 0.0;
    for (const auto& [id, s] : m_content.scannables)
        if (s.kind == "creature") range = std::max(range, m_rules.scanRange(s));
    return range;
}

const Landmark* Session::usable() const {
    return m_usable < m_landmarks.size() ? &m_landmarks[m_usable] : nullptr;
}

void Session::choose(const std::string& choice, const std::string& option) {
    if (m_rules.choose(choice, option)) report();
}

std::vector<std::string> Session::factionLines() const {
    std::vector<std::string> out;
    for (const auto& [id, f] : m_content.factions)
        out.push_back(f.name + ": " + kStandingNames[static_cast<int>(m_rules.standing(id))]);
    return out;
}

std::string Session::wantedLine() const {
    const i64 heat = m_state.heat.level;
    if (heat <= 0 || heat > static_cast<i64>(m_content.heat.size())) {
        if (m_wardens.suspicion() > 0.0) return std::format("A Warden is looking: {:.0f}%", m_wardens.suspicion() * 100.0);
        return {};
    }
    const HeatLevel& level = m_content.heat[static_cast<size_t>(heat - 1)];
    std::string how;
    if (level.escape == HeatLevel::Escape::Unseen) how = "stay out of sight";
    if (level.escape == HeatLevel::Escape::Hidden) how = "get into cover";
    if (level.escape == HeatLevel::Escape::Distance) how = std::format("get {:.0f} m away, or to orbit", level.distance);
    std::string out = std::format("WANTED, Heat {}: {}", heat, m_wardens.seen() ? "they see you" : how);
    if (m_state.heat.timer > 0.0)
        out += std::format(" ({:.0f} s)", std::max(0.0, level.seconds - m_state.heat.timer));
    return out;
}

std::vector<Offer> Session::services() {
    std::vector<Offer> out = m_rules.services(m_state.player.onFoot && atShip());
    if (m_docked) {
        const std::vector<Offer> station = m_rules.stationOffers();
        out.insert(out.end(), station.begin(), station.end());
    }
    return out;
}

void Session::buy(size_t index) {
    const std::vector<Offer> offers = services();
    if (index >= offers.size()) return;
    const std::string& id = offers[index].id;
    const bool done =
        id.starts_with("station:") ? m_rules.stationBuy(id) : m_rules.buy(id, m_state.player.onFoot && atShip());
    if (!done) post(offers[index].refusal);
    report();
}

const Deposit* Session::target() const { return m_target < m_nearby.size() ? &m_nearby[m_target] : nullptr; }

bool Session::canCollect() const {
    const Deposit* d = target();
    return d && m_targetDistance <= kReach && m_state.discoveries.contains(d->scannable);
}

bool Session::atShip() const {
    // A destroyed ship has no place to work on it.
    return !m_hasShip ||
           (m_state.ship.placed && glm::distance(m_state.player.position, m_state.ship.position) <= kShipReach);
}

std::string Session::firstCraftable() const {
    for (const auto& [id, recipe] : m_content.recipes)
        if (m_rules.canCraft(id)) return id;
    return {};
}

std::string Session::prompt() const {
    std::string out;
    if (m_creature) {
        const bool known = m_state.discoveries.contains(m_creature->scannable);
        const std::string name = known ? m_rules.nameOf(m_creature->scannable) : "Unknown creature";
        out = std::format("{}, {:.0f} m", name, m_creature->distance);
        if (!m_state.scanned.contains(m_creature->instance)) out += "   hold [F] to scan";
    } else if (const Deposit* d = target()) {
        const bool known = m_state.discoveries.contains(d->scannable);
        const std::string name = known ? m_rules.nameOf(d->scannable) : "Unknown mineral";
        out = std::format("{}, {:.0f} m", name, m_targetDistance);
        if (canCollect())
            out += "   [R] collect";
        else if (known)
            out += "   get closer to collect";
        if (!m_state.scanned.contains(d->id)) out += "   hold [F] to scan";
    } else if (m_wreck) {
        const bool known = m_state.discoveries.contains(m_wreck->scannable);
        out = std::format("{}, {:.0f} m", known ? m_rules.nameOf(m_wreck->scannable) : "Unknown wreckage",
                          m_wreck->distance);
        if (!m_state.scanned.contains(m_wreck->instance)) out += "   hold [F] to scan";
    }
    if (m_crate && !usable()) out += std::format("{}[V] Pull the salvage crate", out.empty() ? "" : "\n");
    if (const Landmark* l = usable())
        out += std::format("{}[V] {}", out.empty() ? "" : "\n", m_content.interactables.at(l->interactable).prompt);
    if (const std::string recipe = firstCraftable(); !recipe.empty())
        out += std::format("{}{} {}", out.empty() ? "" : "\n", atShip() ? "[T]" : "At the ship:",
                           m_content.recipes.at(recipe).name);
    return out;
}

void Session::post(std::string message) {
    m_messages.push_back(std::move(message));
    ++m_posted;
    while (m_messages.size() > kMessages) m_messages.pop_front();
}

void Session::report() {
    const auto item = [&](const std::string& id) { return m_content.items.at(id).name; };
    const auto objective = [&](const std::string& id) {
        for (const Objective& o : m_content.objectives)
            if (o.id == id) return o.title;
        return id;
    };
    for (const Notice& n : m_rules.takeNotices()) {
        if (m_heard.size() >= kMessages) m_heard.erase(m_heard.begin());
        m_heard.push_back(n.type);
        switch (n.type) {
        case Notice::Type::Discovery:
            post(std::format("Discovered {} (+{} credits)", m_rules.nameOf(n.subject), n.amount));
            break;
        case Notice::Type::ItemGained: post(std::format("+{} {}", n.amount, item(n.subject))); break;
        case Notice::Type::ItemLost: post(std::format("Lost {} {}", n.amount, item(n.subject))); break;
        case Notice::Type::CargoFull: post("Cargo is full"); break;
        case Notice::Type::ObjectiveOpened: // the first is on screen already, and a new game opens quietly
            if (m_state.playTime > 0.0) post("New objective: " + objective(n.subject));
            break;
        case Notice::Type::ObjectiveDone: post("Done: " + objective(n.subject)); break;
        case Notice::Type::Upgrade: post("Upgrade: " + m_content.upgrades.at(n.subject)); break;
        case Notice::Type::Radio: {
            const RadioLine& line = m_content.radio.at(n.subject);
            m_calls.push_back({n.subject, line.speaker, line.text});
            ++m_called;
            while (m_calls.size() > kMessages) m_calls.pop_front();
            break;
        }
        case Notice::Type::Standing:
            post(m_content.factions.at(n.subject).name + " now: " + kStandingNames[n.amount]);
            break;
        case Notice::Type::Offer: post(m_content.choices.at(n.subject).prompt); break;
        case Notice::Type::Heat: post(n.amount > 0 ? std::format("Heat {}", n.amount) : std::string("No longer wanted")); break;
        case Notice::Type::JobDone: post(std::format("Job done: +{} credits", n.amount)); break;
        case Notice::Type::Caught: post("Caught. Get clear before they look again."); break;
        case Notice::Type::ShipLost: post("Ship lost. Your carried cargo is gone."); break;
        }
    }
}

Status Session::save() {
    Status saved = saveGame(m_savePath, m_state);
    post(saved ? std::string("Game saved") : "Could not save: " + saved.error());
    return saved;
}

Result<PlayerView> Session::load() {
    auto loaded = loadGame(m_savePath);
    std::string why = loaded ? std::string() : loaded.error();
    if (loaded && loaded->state.planetSeed != m_state.planetSeed) why = "the save is for another planet";
    if (!why.empty()) {
        post("Could not load: " + why);
        return Error{why};
    }
    const bool older = loaded->state.generatorVersion != m_generator;
    constexpr u32 kLandingMoved = 4; // the last generator version that moved the landing area and the sites
    const bool moved = m_home && loaded->state.generatorVersion < kLandingMoved && m_generator >= kLandingMoved;
    const bool backup = loaded->fromBackup;
    m_state = std::move(loaded->state);
    m_state.generatorVersion = m_generator;
    if (moved) { // ShipMode parks an unplaced ship beside the player
        m_state.ship.placed = false;
        m_state.player.position = *m_home;
        m_state.player.onFoot = false;
    }
    m_rules.resume();
    m_wardens.reset();
    m_inOrbit = false;
    m_docked = false;
    (void)m_rules.takeNotices(); // nothing on loading is news
    m_nearby.clear();
    m_points.clear();
    m_messages.clear();
    m_creature.reset();
    m_wreck.reset();
    m_usable = kNone;
    m_scannedAround = dvec3(0.0);
    m_target = kNone;
    post(backup ? "The save was damaged; loaded the one before it" : "Game loaded");
    if (older) post("The planet has changed since this save");
    if (moved) post("Your ship was moved to the new landing area");

    PlayerView view;
    view.position = m_state.player.position;
    view.yaw = m_state.player.yaw;
    view.pitch = m_state.player.pitch;
    view.onFoot = m_state.player.onFoot;
    return view;
}

} // namespace exo::gameplay
