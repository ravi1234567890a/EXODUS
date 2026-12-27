#include "gameplay/rules.h"

#include <algorithm>
#include <cmath>

namespace exo::gameplay {
namespace {

constexpr i64 kMaxStanding = 100;
constexpr size_t kMaxNameBytes = 32;
constexpr f64 kScannerRangeWithUpgrade = 2.5;

const char* eventName(ShipEvent e) {
    switch (e) {
    case ShipEvent::EnteredAtmosphere: return "entered_atmosphere";
    case ShipEvent::Landed: return "landed";
    case ShipEvent::TookOff: return "took_off";
    case ShipEvent::ReachedOrbit: return "reached_orbit";
    case ShipEvent::Boarded: return "boarded";
    case ShipEvent::Disembarked: return "disembarked";
    case ShipEvent::HardImpact: return "hard_impact";
    case ShipEvent::Destroyed: return "destroyed";
    }
    return "";
}

i64 lookup(const std::map<std::string, i64>& m, const std::string& key) {
    const auto it = m.find(key);
    return it == m.end() ? 0 : it->second;
}

} // namespace

void Rules::newGame(u64 planetSeed, u32 generatorVersion) {
    m_state = {};
    m_announced.clear();
    m_notices.clear();
    stopScan();
    m_state.planetSeed = planetSeed;
    m_state.generatorVersion = generatorVersion;
    m_state.credits = m_content.tuning.startCredits;
    for (const auto& [id, f] : m_content.factions)
        m_state.standing[id] = std::clamp(f.start, -kMaxStanding, kMaxStanding);
    apply(m_content.tuning.start);
    updateObjectives();
}

void Rules::resume() {
    m_announced.clear();
    m_notices.clear();
    stopScan();
    for (const auto& [id, f] : m_content.factions) m_state.standing.try_emplace(id, f.start);
    if (!job()) m_state.job.clear(), m_state.jobProgress = 0;
    if (!contract()) m_state.contract.clear(), m_state.contractProgress = 0;
    // A save may name a level that the data no longer has, which nothing could then clear.
    m_state.heat.level = std::clamp<i64>(m_state.heat.level, 0, static_cast<i64>(m_content.heat.size()));
    updateObjectives();
}

void Rules::shipEvent(ShipEvent event) {
    if (event == ShipEvent::Destroyed) {
        // Costs what capture costs. The story, discoveries and what is stored aboard survive.
        loseCargo();
        loseCrate();
        setHeat(0);
        m_state.ship = {};
        m_state.player.onFoot = false;
        notify(Notice::Type::ShipLost, {});
        return;
    }
    const std::string name = eventName(event);
    for (const Objective& o : m_content.objectives) {
        if (!isOpen(o)) continue;
        // "Reach orbit" after fitting the core must not be satisfied by a flight made before it was fitted.
        const bool ready = std::all_of(o.tasks.begin(), o.tasks.end(),
                                       [&](const Task& t) { return t.type == Task::Type::OnEvent || stateTaskMet(t); });
        if (!ready) continue;
        auto& counts = m_state.eventCounts[o.id];
        counts.resize(o.tasks.size(), 0);
        for (size_t i = 0; i < o.tasks.size(); ++i)
            if (o.tasks[i].type == Task::Type::OnEvent && o.tasks[i].subject == name) ++counts[i];
    }
    updateObjectives();
}

bool Rules::stateTaskMet(const Task& t) const {
    switch (t.type) {
    case Task::Type::Has: return count(t.subject) >= t.count;
    case Task::Type::Upgrade: return m_state.upgrades.contains(t.subject);
    case Task::Type::Flag: return m_state.flags.contains(t.subject);
    case Task::Type::Scanned: {
        const auto it = m_state.discoveries.find(t.subject);
        return it != m_state.discoveries.end() && it->second.count >= t.count;
    }
    case Task::Type::ScannedKind: { // different species or minerals of one kind
        i64 found = 0;
        for (const auto& [id, d] : m_state.discoveries) {
            const auto s = m_content.scannables.find(id);
            if (s != m_content.scannables.end() && s->second.kind == t.subject) ++found;
        }
        return found >= t.count;
    }
    case Task::Type::OnEvent: return false;
    }
    return false;
}

bool Rules::isOpen(const Objective& o) const {
    return !m_state.completed.contains(o.id) &&
           std::all_of(o.after.begin(), o.after.end(), [&](const auto& a) { return m_state.completed.contains(a); });
}

void Rules::updateObjectives() {
    // Finishing one can open or finish others.
    for (bool changed = true; changed;) {
        changed = false;
        for (const Objective& o : m_content.objectives) {
            if (!isOpen(o)) continue;
            if (m_announced.insert(o.id).second) notify(Notice::Type::ObjectiveOpened, o.id);
            const auto counts = m_state.eventCounts.find(o.id);
            bool done = true;
            for (size_t i = 0; i < o.tasks.size() && done; ++i) {
                const Task& t = o.tasks[i];
                if (t.type != Task::Type::OnEvent)
                    done = stateTaskMet(t);
                else
                    done = counts != m_state.eventCounts.end() && i < counts->second.size() &&
                           counts->second[i] >= t.count;
            }
            if (!done) continue;
            m_state.completed.insert(o.id);
            m_state.eventCounts.erase(o.id);
            notify(Notice::Type::ObjectiveDone, o.id);
            apply(o.effects);
            changed = true;
        }
    }
}

void Rules::apply(const std::vector<Effect>& effects) {
    for (const Effect& e : effects) {
        switch (e.type) {
        case Effect::Type::Credits: m_state.credits = std::max<i64>(0, m_state.credits + e.amount); break;
        case Effect::Type::Give:
            // Story items go to the ship's storage, so that a full bag can never block the story.
            if (m_content.items.at(e.subject).story) {
                m_state.storage[e.subject] += e.amount;
                notify(Notice::Type::ItemGained, e.subject, e.amount);
            } else {
                addCargo(e.subject, e.amount);
            }
            break;
        case Effect::Type::Take: take(e.subject, e.amount); break;
        case Effect::Type::Standing: {
            const Standing before = standing(e.subject);
            i64& score = m_state.standing[e.subject];
            score = std::clamp(score + e.amount, -kMaxStanding, kMaxStanding);
            if (standing(e.subject) != before)
                notify(Notice::Type::Standing, e.subject, static_cast<i64>(standing(e.subject)));
            break;
        }
        case Effect::Type::Flag: m_state.flags.insert(e.subject); break;
        case Effect::Type::Upgrade:
            if (m_state.upgrades.insert(e.subject).second) notify(Notice::Type::Upgrade, e.subject);
            break;
        case Effect::Type::Radio:
            m_state.radio.push_back(e.subject);
            notify(Notice::Type::Radio, e.subject);
            break;
        case Effect::Type::Offer:
            if (!m_state.chosen.contains(e.subject) && m_state.offered.insert(e.subject).second)
                notify(Notice::Type::Offer, e.subject);
            break;
        case Effect::Type::Heat: alarm(e.amount); break;
        case Effect::Type::ClearHeat: setHeat(0); break;
        case Effect::Type::Debt: {
            const bool owed = m_state.debt > 0;
            m_state.debt = std::max<i64>(0, m_state.debt + e.amount);
            if (owed && m_state.debt == 0) debtCleared();
            break;
        }
        }
    }
}

f64 Rules::scanRange(const Scannable& s) const {
    f64 range = m_state.upgrades.contains("scanner_repaired") ? s.range * kScannerRangeWithUpgrade : s.range;
    for (const std::string& id : m_state.crew)
        if (const auto who = m_content.crew.find(id); who != m_content.crew.end()) range *= who->second.scanRange;
    return range;
}

f64 Rules::scan(const ScanTarget& target, f64 seconds) {
    const auto found = m_content.scannables.find(target.scannable);
    if (found == m_content.scannables.end() || target.instance == 0 || m_state.scanned.contains(target.instance) ||
        !(target.distance <= scanRange(found->second))) {
        stopScan();
        return 0.0;
    }
    if (m_scanInstance != target.instance) m_scanInstance = target.instance, m_scanTime = 0.0;
    m_scanTime += seconds;
    if (m_scanTime < found->second.seconds) return m_scanTime / found->second.seconds;

    stopScan();
    m_state.scanned.insert(target.instance);
    if (const Job* j = job(); j && j->goal == Job::Goal::Scan && found->second.kind == j->target &&
                              m_state.jobProgress < j->count)
        ++m_state.jobProgress;
    if (const Contract* c = contract(); c && c->goal == Contract::Goal::Scan && found->second.kind == c->target)
        m_state.contractProgress = std::min(m_state.contractProgress + 1, c->count * m_state.contractSize);
    auto [it, first] = m_state.discoveries.try_emplace(target.scannable);
    ++it->second.count;
    if (first) {
        it->second.direction = target.direction;
        it->second.playTime = m_state.playTime;
        m_state.credits += found->second.credits;
        notify(Notice::Type::Discovery, target.scannable, found->second.credits);
    }
    updateObjectives();
    return 1.0;
}

std::string Rules::nameOf(const std::string& scannable) const {
    const auto d = m_state.discoveries.find(scannable);
    if (d != m_state.discoveries.end() && !d->second.customName.empty()) return d->second.customName;
    const auto s = m_content.scannables.find(scannable);
    return s == m_content.scannables.end() ? scannable : s->second.name;
}

bool Rules::rename(const std::string& scannable, const std::string& name) {
    const auto d = m_state.discoveries.find(scannable);
    if (d == m_state.discoveries.end()) return false;
    std::string clean;
    for (const char c : name)
        if (static_cast<unsigned char>(c) >= 32 && c != 127) clean += c;
    if (clean.size() > kMaxNameBytes) {
        size_t end = kMaxNameBytes;
        while (end > 0 && (static_cast<unsigned char>(clean[end]) & 0xC0) == 0x80) --end; // never split a letter
        clean.resize(end);
    }
    while (!clean.empty() && clean.back() == ' ') clean.pop_back();
    clean.erase(0, clean.find_first_not_of(' '));
    d->second.customName = clean; // empty restores the standard name
    return true;
}

i64 Rules::cargoUsed() const {
    i64 used = 0;
    for (const auto& [id, n] : m_state.cargo) {
        const auto item = m_content.items.find(id);
        if (item != m_content.items.end()) used += item->second.bulk * n;
    }
    return used;
}

i64 Rules::count(const std::string& item) const { return lookup(m_state.cargo, item) + lookup(m_state.storage, item); }

void Rules::addCargo(const std::string& item, i64 n) {
    const i64 bulk = m_content.items.at(item).bulk;
    const i64 room = bulk > 0 ? (cargoCapacity() - cargoUsed()) / bulk : n;
    const i64 taken = std::clamp<i64>(n, 0, std::max<i64>(room, 0));
    if (taken > 0) {
        m_state.cargo[item] += taken;
        notify(Notice::Type::ItemGained, item, taken);
    }
    if (taken < n) notify(Notice::Type::CargoFull, item, n - taken);
}

void Rules::take(const std::string& item, i64 n) {
    for (auto* pile : {&m_state.storage, &m_state.cargo}) {
        const auto it = pile->find(item);
        if (it == pile->end() || n <= 0) continue;
        const i64 taken = std::min(it->second, n);
        it->second -= taken;
        n -= taken;
        if (it->second == 0) pile->erase(it);
    }
}

bool Rules::collect(u64 deposit, const std::string& scannable) {
    const auto s = m_content.scannables.find(scannable);
    if (s == m_content.scannables.end() || s->second.item.empty() || s->second.yield <= 0) return false;
    if (m_state.collected.contains(deposit)) return false;
    // The whole deposit or none of it: what did not fit would otherwise be gone for good.
    if (cargoUsed() + m_content.items.at(s->second.item).bulk * s->second.yield > cargoCapacity()) {
        notify(Notice::Type::CargoFull, s->second.item, s->second.yield);
        return false;
    }
    m_state.collected.insert(deposit);
    addCargo(s->second.item, s->second.yield);
    updateObjectives();
    return true;
}

bool Rules::store(const std::string& item, i64 n) {
    const i64 moved = std::min(n, lookup(m_state.cargo, item));
    if (moved <= 0) return false;
    if ((m_state.cargo[item] -= moved) == 0) m_state.cargo.erase(item);
    m_state.storage[item] += moved;
    return true;
}

bool Rules::withdraw(const std::string& item, i64 n) {
    const auto def = m_content.items.find(item);
    if (def == m_content.items.end()) return false;
    i64 moved = std::min(n, lookup(m_state.storage, item));
    if (def->second.bulk > 0)
        moved = std::min(moved, std::max<i64>(0, cargoCapacity() - cargoUsed()) / def->second.bulk);
    if (moved <= 0) return false;
    if ((m_state.storage[item] -= moved) == 0) m_state.storage.erase(item);
    m_state.cargo[item] += moved;
    return true;
}

bool Rules::canUse(const std::string& interactable) const {
    const auto i = m_content.interactables.find(interactable);
    return i != m_content.interactables.end() && !m_state.used.contains(interactable) &&
           (i->second.requires_.empty() || m_state.upgrades.contains(i->second.requires_));
}

bool Rules::use(const std::string& interactable) {
    if (!canUse(interactable)) return false;
    m_state.used.insert(interactable);
    apply(m_content.interactables.at(interactable).effects);
    updateObjectives();
    return true;
}

bool Rules::canCraft(const std::string& recipe) const {
    const auto r = m_content.recipes.find(recipe);
    if (r == m_content.recipes.end()) return false;
    for (const Effect& e : r->second.effects) // nothing is built twice
        if (e.type == Effect::Type::Upgrade && m_state.upgrades.contains(e.subject)) return false;
    std::map<std::string, i64> needed;
    for (const Effect& e : r->second.cost) needed[e.subject] += e.amount;
    return std::all_of(needed.begin(), needed.end(), [&](const auto& n) { return count(n.first) >= n.second; });
}

bool Rules::craft(const std::string& recipe) {
    if (!canCraft(recipe)) return false;
    const Recipe& r = m_content.recipes.at(recipe);
    apply(r.cost);
    apply(r.effects);
    updateObjectives();
    return true;
}

Standing Rules::standing(const std::string& faction) const {
    const Tuning& t = m_content.tuning;
    const i64 score = lookup(m_state.standing, faction);
    if (score < t.huntedBelow) return Standing::Hunted;
    if (score < t.distrustedBelow) return Standing::Distrusted;
    if (score < t.trustedFrom) return Standing::Neutral;
    if (score < t.familyFrom) return Standing::Trusted;
    return Standing::Family;
}

bool Rules::choose(const std::string& choice, const std::string& option) {
    const auto c = m_content.choices.find(choice);
    if (c == m_content.choices.end() || !m_state.offered.contains(choice)) return false;
    for (const ChoiceOption& o : c->second.options) {
        if (o.id != option) continue;
        m_state.offered.erase(choice);
        m_state.chosen[choice] = option;
        apply(o.effects);
        updateObjectives();
        return true;
    }
    return false;
}

// Credits in `effects`, bettered by the standing: `sign` -1 takes the bonus off a price, +1 adds it to earnings.
std::vector<Effect> Rules::priced(const std::vector<Effect>& effects, const std::string& faction, f64 sign) const {
    const Standing where = standing(faction);
    const f64 bonus = where == Standing::Family    ? m_content.tuning.familyBonus
                      : where == Standing::Trusted ? m_content.tuning.trustedBonus
                                                   : 0.0;
    std::vector<Effect> out = effects;
    for (Effect& e : out)
        if (e.type == Effect::Type::Credits)
            e.amount = static_cast<i64>(std::llround(static_cast<f64>(e.amount) * (1.0 + sign * bonus)));
    return out;
}

std::string Rules::refusal(const Service& s) const {
    if (static_cast<int>(standing(s.faction)) < s.atLeast)
        return m_content.factions.at(s.faction).name + " will not deal with you";
    for (const Effect& e : priced(s.cost, s.faction, -1.0)) {
        if (e.type == Effect::Type::Take && count(e.subject) < e.amount)
            return "needs " + std::to_string(e.amount) + " " + m_content.items.at(e.subject).name;
        if (e.type == Effect::Type::Credits && m_state.credits < e.amount) return "not enough credits";
    }
    return {};
}

std::vector<Offer> Rules::services(bool atShip) const {
    std::vector<Offer> out;
    for (const auto& [id, s] : m_content.services) {
        if (s.where == Service::Where::Ship ? !atShip : m_state.heat.level <= 0) continue;
        if (static_cast<int>(standing(s.faction)) > s.atMost) continue;
        std::string text = s.label;
        for (const Effect& e : priced(s.cost, s.faction, -1.0))
            if (e.type == Effect::Type::Credits) text += " for " + std::to_string(e.amount) + " cr";
        for (const Effect& e : priced(s.effects, s.faction, 1.0))
            if (e.type == Effect::Type::Credits) text += " (+" + std::to_string(e.amount) + " cr)";
        out.push_back({id, std::move(text), refusal(s)});
    }
    if (!atShip) return out;
    if (job()) {
        out.push_back({"job:", "Drop the job", {}});
        return out;
    }
    for (const auto& [id, j] : m_content.jobs) {
        if (!j.after.empty() && !m_state.upgrades.contains(j.after)) continue;
        // Work is not offered to someone they will not deal with.
        if (standing(j.faction) < Standing::Neutral) continue;
        std::string text = "Job: " + j.label;
        for (const Effect& e : priced(j.effects, j.faction, 1.0))
            if (e.type == Effect::Type::Credits) text += " (+" + std::to_string(e.amount) + " cr)";
        out.push_back({"job:" + id, std::move(text), {}});
    }
    return out;
}

const Job* Rules::job() const {
    const auto found = m_content.jobs.find(m_state.job);
    return found == m_content.jobs.end() ? nullptr : &found->second;
}

std::string Rules::jobText() const {
    const Job* j = job();
    if (!j) return {};
    if (m_state.jobProgress >= j->count) return j->label + ": bring it back to the ship";
    if (j->goal == Job::Goal::Scan)
        return j->label + ": " + std::to_string(m_state.jobProgress) + " of " + std::to_string(j->count);
    return j->label + ": go there and pull the crate";
}

bool Rules::pullCrate() {
    const Job* j = job();
    if (!j || j->goal != Job::Goal::Salvage || m_state.jobProgress >= j->count) return false;
    m_state.jobProgress = j->count;
    if (j->heat > 0) alarm(j->heat);
    return true;
}

void Rules::reportAtShip() {
    const Job* j = job();
    if (!j || m_state.jobProgress < j->count) return;
    const std::vector<Effect> pay = priced(j->effects, j->faction, 1.0);
    m_state.job.clear();
    m_state.jobProgress = 0;
    apply(pay);
    for (const Effect& e : pay)
        if (e.type == Effect::Type::Credits) notify(Notice::Type::JobDone, {}, e.amount);
    updateObjectives();
}

void Rules::loseCrate() {
    if (const Job* j = job(); j && j->goal == Job::Goal::Salvage) m_state.jobProgress = 0;
}

bool Rules::buy(const std::string& service, bool atShip) {
    if (service.starts_with("job:")) {
        const auto listed = services(atShip);
        if (std::none_of(listed.begin(), listed.end(), [&](const Offer& o) { return o.id == service; })) return false;
        m_state.job = service.substr(4);
        m_state.jobProgress = 0;
        return true;
    }
    const auto offers = services(atShip);
    const auto offer = std::find_if(offers.begin(), offers.end(), [&](const Offer& o) { return o.id == service; });
    if (offer == offers.end() || !offer->refusal.empty()) return false;
    const Service& s = m_content.services.at(service);
    // Priced before anything changes, so that a service which raises standing charges the old price.
    const std::vector<Effect> cost = priced(s.cost, s.faction, -1.0);
    const std::vector<Effect> effects = priced(s.effects, s.faction, 1.0);
    for (const Effect& e : cost) {
        if (e.type == Effect::Type::Credits)
            m_state.credits -= e.amount;
        else
            apply({e});
    }
    apply(effects);
    updateObjectives();
    return true;
}

std::string Rules::hunter() const {
    for (const auto& [id, f] : m_content.factions)
        if (standing(id) == Standing::Hunted) return id;
    return {};
}

void Rules::ambushed() {
    loseCargo();
    loseCrate();
    notify(Notice::Type::Caught, {});
}

void Rules::setHeat(i64 level) {
    level = std::clamp<i64>(level, 0, static_cast<i64>(m_content.heat.size()));
    m_state.heat.timer = 0.0;
    if (level == m_state.heat.level) return;
    m_state.heat.level = level;
    notify(Notice::Type::Heat, {}, level);
}

void Rules::alarm(i64 level) { setHeat(std::max(level, m_state.heat.level)); }

void Rules::updatePursuit(const Pursuit& p, f64 seconds) {
    HeatState& h = m_state.heat;
    if (h.level <= 0 || h.level > static_cast<i64>(m_content.heat.size())) return;
    const HeatLevel& level = m_content.heat[static_cast<size_t>(h.level - 1)];
    bool escaping = !p.seen;
    if (level.escape == HeatLevel::Escape::Hidden) escaping = escaping && p.inCover;
    if (level.escape == HeatLevel::Escape::Distance)
        escaping = escaping && (p.inOrbit || p.distanceFromLastSeen >= level.distance);
    h.timer = escaping ? h.timer + seconds : 0.0;
    f64 needed = level.seconds;
    for (const std::string& id : m_state.crew)
        if (const auto who = m_content.crew.find(id); who != m_content.crew.end()) needed *= who->second.escape;
    if (h.timer >= needed) setHeat(0);
}

void Rules::caught() {
    if (m_state.heat.level <= 0) return;
    loseCargo();
    loseCrate();
    notify(Notice::Type::Caught, {});
    setHeat(0);
}

void Rules::loseCargo() {
    // Only what is carried and can be found again. Discoveries, story items and the ship's storage are safe.
    for (auto it = m_state.cargo.begin(); it != m_state.cargo.end();) {
        const auto item = m_content.items.find(it->first);
        if (item != m_content.items.end() && item->second.story) {
            ++it;
            continue;
        }
        notify(Notice::Type::ItemLost, it->first, it->second);
        it = m_state.cargo.erase(it);
    }
}

} // namespace exo::gameplay
