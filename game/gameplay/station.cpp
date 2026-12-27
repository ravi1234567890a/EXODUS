// The relay station's rules: what it pays, which contracts are on its board and what paying the debt does.
// Everything it offers follows from the planet's seed and the market period, so loading a save changes nothing.
#include "core/random.h"
#include "gameplay/rules.h"

#include <algorithm>
#include <cmath>

namespace exo::gameplay {
namespace {

constexpr i64 kGlutPerUnit = 1;  // percent off the price for each unit already sold this period
constexpr i64 kGlutFloor = 50;   // percent of the price that is always paid
constexpr size_t kMaxOffers = 3; // contracts listed; more would run out of number keys

u64 hashText(u64 h, const std::string& text) {
    for (const char c : text) h = mix64(h ^ static_cast<u8>(c));
    return h;
}

std::string filled(std::string label, i64 count) {
    if (const auto at = label.find("%n"); at != std::string::npos) label.replace(at, 2, std::to_string(count));
    return label;
}

} // namespace

bool Rules::stationOpen() const {
    const Station& s = m_content.station;
    return !s.name.empty() && m_state.heat.level <= 0 && (s.opens.empty() || m_state.flags.contains(s.opens));
}

std::string Rules::stationRefusal() const {
    if (stationOpen()) return {};
    return m_content.station.name +
           (m_state.heat.level > 0 ? " will not open for a wanted ship" : " has no berth for you yet");
}

const ShipType* Rules::shipType() const {
    if (const auto found = m_content.ships.find(m_state.hullType); found != m_content.ships.end())
        return &found->second;
    for (const auto& [id, s] : m_content.ships)
        if (s.starter) return &s;
    return nullptr;
}

i64 Rules::holdOf(const ShipType& ship) const { return ship.cargo > 0 ? ship.cargo : m_content.tuning.cargoCapacity; }

i64 Rules::cargoCapacity() const {
    const ShipType* ship = shipType();
    return (ship ? holdOf(*ship) : m_content.tuning.cargoCapacity) + crewCargo();
}

i64 Rules::crewCargo() const {
    i64 extra = 0;
    for (const std::string& id : m_state.crew)
        if (const auto who = m_content.crew.find(id); who != m_content.crew.end()) extra += who->second.cargo;
    return extra;
}

f64 Rules::crewSpeed() const {
    f64 speed = 1.0;
    for (const std::string& id : m_state.crew)
        if (const auto who = m_content.crew.find(id); who != m_content.crew.end()) speed *= who->second.speed;
    return speed;
}

i64 Rules::progress(const CrewMember& who) const {
    if (who.goal == CrewMember::Goal::Pay) return std::min(m_state.credits, who.count);
    if (who.goal == CrewMember::Goal::Deliver) return std::min(count(who.target), who.count);
    i64 scanned = 0;
    for (const auto& [id, d] : m_state.discoveries)
        if (const auto s = m_content.scannables.find(id); s != m_content.scannables.end() && s->second.kind == who.target)
            scanned += d.count;
    return std::min(scanned, who.count);
}

void Rules::talk(const std::string& id) {
    const CrewMember& who = m_content.crew.at(id);
    if (progress(who) < who.count) {
        m_state.radio.push_back(id + "_asks");
        notify(Notice::Type::Radio, id + "_asks");
        return;
    }
    if (who.goal == CrewMember::Goal::Pay) m_state.credits -= who.count;
    if (who.goal == CrewMember::Goal::Deliver) take(who.target, who.count);
    m_state.crew.insert(id);
    m_state.radio.push_back(id + "_joins");
    notify(Notice::Type::Radio, id + "_joins");
}

// Every ship but the one being flown: owned ones to change to, the rest for sale.
std::vector<Offer> Rules::shipyardOffers() const {
    std::vector<Offer> out;
    for (const auto& [id, ship] : m_content.ships) {
        if (&ship == shipType()) continue;
        const bool owned = ship.starter || m_state.ownedShips.contains(id);
        std::string refusal;
        const i64 hold = holdOf(ship) + crewCargo();
        if (!owned && !ship.faction.empty() && standing(ship.faction) < Standing::Neutral)
            refusal = m_content.factions.at(ship.faction).name + " will not sell to you";
        else if (!owned && m_state.credits < ship.price)
            refusal = "not enough credits";
        else if (cargoUsed() > hold)
            refusal = "your cargo will not fit its hold of " + std::to_string(hold);
        const std::string what = owned ? "Fly the " + ship.name
                                       : "Buy the " + ship.name + ", " + std::to_string(ship.price) + " cr";
        out.push_back({"station:ship:" + id, what + ": " + ship.about, std::move(refusal)});
    }
    for (const auto& [id, who] : m_content.crew) {
        if (m_state.crew.contains(id)) continue;
        std::string refusal;
        std::string text = who.name + ", " + who.role + ": " + who.perk;
        if (m_state.debt > 0)
            refusal = who.name + " will not sign on while you owe the Cutters";
        else if (standing(who.faction) < Standing::Neutral)
            refusal = who.name + " will not be seen with you while the " + m_content.factions.at(who.faction).name +
                      " distrust you";
        else if (progress(who) < who.count)
            text += " (" + std::to_string(progress(who)) + " of " + std::to_string(who.count) + ")";
        out.push_back({"station:crew:" + id, std::move(text), std::move(refusal)});
    }
    out.push_back({"station:yard", "Back to the market", {}});
    return out;
}

void Rules::updateMarket() {
    const i64 period = static_cast<i64>(m_state.playTime / m_content.station.marketSeconds);
    if (period == m_state.marketPeriod) return;
    m_state.marketPeriod = period;
    m_state.sold.clear();
    m_state.contractsDone.clear();
}

i64 Rules::price(const std::string& item) const {
    const auto t = m_content.trades.find(item);
    if (t == m_content.trades.end()) return 0;
    const u64 draw = mix64(hashText(m_state.planetSeed, item) ^ static_cast<u64>(m_state.marketPeriod));
    const i64 swing = t->second.swing;
    const i64 moved = 100 - swing + static_cast<i64>(draw % static_cast<u64>(2 * swing + 1));
    const auto sold = m_state.sold.find(item);
    const i64 glut = sold == m_state.sold.end() ? 0 : sold->second * kGlutPerUnit;
    const i64 kept = std::max(kGlutFloor, 100 - glut);
    return std::max<i64>(1, t->second.price * moved * kept / 10000);
}

const Contract* Rules::contract() const {
    const auto found = m_content.contracts.find(m_state.contract);
    return found == m_content.contracts.end() ? nullptr : &found->second;
}

i64 Rules::contractSize(const std::string& id) const {
    const u64 draw = mix64(hashText(~m_state.planetSeed, id) ^ static_cast<u64>(m_state.marketPeriod));
    return 1 + static_cast<i64>(draw % static_cast<u64>(m_content.station.sizes));
}

// The contracts on offer this period: a draw from those whose factions will deal with the player.
std::vector<std::string> Rules::board() const {
    std::vector<std::pair<u64, std::string>> drawn;
    std::vector<std::string> away; // deliveries of what only another world has
    for (const auto& [id, c] : m_content.contracts) {
        if (standing(c.faction) < Standing::Neutral) continue;
        if (c.goal == Contract::Goal::Deliver && m_content.offWorld(c.target))
            away.push_back(id);
        else
            drawn.emplace_back(mix64(hashText(m_state.planetSeed, id) + static_cast<u64>(m_state.marketPeriod)), id);
    }
    std::sort(drawn.begin(), drawn.end());
    // One of those is always listed first, taking turns, so that there is always a reason to travel.
    if (!away.empty())
        drawn.insert(drawn.begin(), {0, away[static_cast<size_t>(m_state.marketPeriod) % away.size()]});
    drawn.resize(std::min({drawn.size(), static_cast<size_t>(m_content.station.boardSize), kMaxOffers}));
    std::vector<std::string> out;
    for (auto& [order, id] : drawn)
        if (!m_state.contractsDone.contains(id)) out.push_back(std::move(id));
    return out;
}

std::vector<Effect> Rules::contractPay(const Contract& c, i64 size) const {
    std::vector<Effect> pay = priced(c.effects, c.faction, 1.0);
    for (Effect& e : pay)
        if (e.type == Effect::Type::Credits || e.type == Effect::Type::Debt || e.type == Effect::Type::Give)
            e.amount *= size;
    return pay;
}

std::string Rules::contractText() const {
    const Contract* c = contract();
    if (!c) return {};
    const i64 wanted = c->count * m_state.contractSize;
    const std::string label = filled(c->label, wanted);
    const i64 have = c->goal == Contract::Goal::Scan ? m_state.contractProgress : std::min(count(c->target), wanted);
    if (have >= wanted) return label + ": hand it in at " + m_content.station.name;
    return label + ": " + std::to_string(have) + " of " + std::to_string(wanted);
}

std::vector<Offer> Rules::stationOffers() {
    std::vector<Offer> out;
    if (!stationOpen()) return out;
    updateMarket();
    if (m_yard) return shipyardOffers();
    // What came from another world is listed only while there is a lot to sell, and last: there are nine number keys.
    std::vector<Offer> away;
    for (const auto& [item, t] : m_content.trades) {
        const bool offWorld = m_content.offWorld(item);
        if (offWorld && count(item) < t.lot) continue;
        const std::string& name = m_content.items.at(item).name;
        const std::string lot = std::to_string(t.lot);
        (offWorld ? away : out).push_back({"station:sell:" + item,
                       "Sell " + lot + " " + name + " (+" +
                           std::to_string(price(item) * t.lot) + " cr)",
                       count(item) >= t.lot ? std::string() : "needs " + lot + " " + name});
    }
    if (m_state.debt > 0) {
        const i64 some = std::min(m_content.station.payment, m_state.debt);
        out.push_back({"station:pay", "Pay " + std::to_string(some) + " cr of the debt",
                       m_state.credits >= some ? std::string() : "not enough credits"});
        out.push_back({"station:payall", "Pay all you can towards the debt",
                       m_state.credits > 0 ? std::string() : "not enough credits"});
    }
    if (m_content.ships.size() > 1 || !m_content.crew.empty()) out.push_back({"station:yard", "Walk the station: ships and crew", {}});
    if (const Contract* c = contract()) {
        const i64 wanted = c->count * m_state.contractSize;
        const bool ready = (c->goal == Contract::Goal::Scan ? m_state.contractProgress : count(c->target)) >= wanted;
        out.push_back({"station:turnin", "Hand in: " + filled(c->label, wanted), ready ? "" : "not finished"});
        out.push_back({"station:drop", "Drop the contract", {}});
        out.insert(out.end(), away.begin(), away.end());
        return out;
    }
    for (const std::string& id : board()) {
        const Contract& c = m_content.contracts.at(id);
        const i64 size = contractSize(id);
        std::string text = "Contract: " + filled(c.label, c.count * size);
        for (const Effect& e : contractPay(c, size)) {
            if (e.type == Effect::Type::Credits) text += " (+" + std::to_string(e.amount) + " cr)";
            if (e.type == Effect::Type::Debt) text += " (" + std::to_string(-e.amount) + " cr off the debt)";
        }
        out.push_back({"station:take:" + id, std::move(text), {}});
    }
    out.insert(out.end(), away.begin(), away.end());
    return out;
}

bool Rules::stationBuy(const std::string& id) {
    const std::vector<Offer> offers = stationOffers();
    const auto offer = std::find_if(offers.begin(), offers.end(), [&](const Offer& o) { return o.id == id; });
    if (offer == offers.end() || !offer->refusal.empty()) return false;
    if (id == "station:yard") {
        m_yard = !m_yard;
    } else if (id.starts_with("station:crew:")) {
        talk(id.substr(13));
    } else if (id.starts_with("station:ship:")) {
        const std::string ship = id.substr(13);
        const ShipType& type = m_content.ships.at(ship);
        if (!type.starter && !m_state.ownedShips.contains(ship)) {
            m_state.credits -= type.price;
            m_state.ownedShips.insert(ship);
        }
        m_state.hullType = type.starter ? std::string() : ship;
    } else if (id.starts_with("station:sell:")) {
        const std::string item = id.substr(13);
        const i64 lot = m_content.trades.at(item).lot;
        const i64 pay = price(item) * lot; // before the sale lowers it
        take(item, lot);
        m_state.sold[item] += lot;
        apply({{Effect::Type::Credits, {}, pay}});
    } else if (id == "station:pay" || id == "station:payall") {
        const i64 most = id == "station:pay" ? m_content.station.payment : m_state.credits;
        const i64 paid = std::min({most, m_state.credits, m_state.debt});
        m_state.credits -= paid;
        apply({{Effect::Type::Debt, {}, -paid}});
    } else if (id.starts_with("station:take:")) {
        m_state.contract = id.substr(13);
        m_state.contractSize = contractSize(m_state.contract);
        m_state.contractProgress = 0;
        m_state.contractsDone.insert(m_state.contract);
    } else if (id == "station:turnin") {
        const Contract& c = *contract();
        if (c.goal == Contract::Goal::Deliver) take(c.target, c.count * m_state.contractSize);
        const std::vector<Effect> pay = contractPay(c, m_state.contractSize);
        m_state.contract.clear();
        m_state.contractProgress = 0;
        apply(pay);
        for (const Effect& e : pay)
            if (e.type == Effect::Type::Credits) notify(Notice::Type::JobDone, {}, e.amount);
    } else { // station:drop
        m_state.contract.clear();
        m_state.contractProgress = 0;
    }
    updateObjectives();
    return true;
}

void Rules::debtCleared() { apply(m_content.station.cleared); }

} // namespace exo::gameplay
