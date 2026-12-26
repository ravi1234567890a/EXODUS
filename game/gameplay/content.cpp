#include "gameplay/content.h"

#include "core/config.h"
#include "core/file.h"

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <set>

namespace exo::gameplay {
namespace {

std::vector<std::string> split(std::string_view text, char separator) {
    std::vector<std::string> out;
    while (!text.empty()) {
        const auto at = text.find(separator);
        std::string_view part = text.substr(0, at);
        text = at == std::string_view::npos ? std::string_view{} : text.substr(at + 1);
        while (!part.empty() && part.front() == ' ') part.remove_prefix(1);
        while (!part.empty() && part.back() == ' ') part.remove_suffix(1);
        if (!part.empty()) out.emplace_back(part);
    }
    return out;
}

bool toInt(const std::string& text, i64& out) {
    const auto r = std::from_chars(text.data(), text.data() + text.size(), out);
    return r.ec == std::errc{} && r.ptr == text.data() + text.size();
}

bool isId(std::string_view s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    });
}

// The fields of one [type.id] section. Every field read is ticked off, so that a misspelt one is reported.
class Section {
public:
    Section(std::string name, std::map<std::string, std::string> fields, std::vector<std::string>& errors)
        : m_name(std::move(name)), m_fields(std::move(fields)), m_errors(errors) {}
    ~Section() {
        for (const auto& [key, value] : m_fields)
            if (!m_read.contains(key)) fail("unknown field '" + key + "'");
    }

    std::string text(const char* key, std::string fallback = {}) {
        m_read.insert(key);
        const auto it = m_fields.find(key);
        return it == m_fields.end() ? fallback : it->second;
    }
    std::string required(const char* key) {
        std::string v = text(key);
        if (v.empty()) fail(std::string("needs '") + key + "'");
        return v;
    }
    i64 integer(const char* key, i64 fallback) {
        const std::string v = text(key);
        i64 out = fallback;
        if (!v.empty() && !toInt(v, out)) fail(std::string("'") + key + "' is not a whole number");
        return out;
    }
    f64 number(const char* key, f64 fallback) {
        m_read.insert(key);
        Config c;
        if (const auto it = m_fields.find(key); it != m_fields.end()) c.set("v", it->second);
        return c.getFloat("v", fallback);
    }
    std::vector<std::string> list(const char* key) { return split(text(key), ','); }

    // The biomes listed, as indices into the names of `world`: "", "moon", "desert" or "ice".
    std::vector<u8> biomes(const char* key, const std::string& world = {}) {
        std::vector<std::string_view> names(std::begin(kBiomeNames), std::end(kBiomeNames));
        if (world == "moon")
            names.assign(std::begin(kMoonBiomeNames), std::end(kMoonBiomeNames));
        else if (world == "desert")
            names.assign(std::begin(kDesertBiomeNames), std::end(kDesertBiomeNames));
        else if (world == "ice")
            names.assign(std::begin(kIceBiomeNames), std::end(kIceBiomeNames));
        else if (!world.empty())
            fail("unknown world '" + world + "'");
        std::vector<u8> out;
        for (const auto& biome : list(key)) {
            const auto found = std::find(names.begin(), names.end(), biome);
            if (found == names.end())
                fail("unknown biome '" + biome + "'");
            else
                out.push_back(static_cast<u8>(found - names.begin()));
        }
        return out;
    }

    std::vector<Effect> effects(const char* key) {
        static const std::map<std::string, Effect::Type> kVerbs = {
            {"credits", Effect::Type::Credits},   {"give", Effect::Type::Give},   {"take", Effect::Type::Take},
            {"standing", Effect::Type::Standing}, {"flag", Effect::Type::Flag},   {"upgrade", Effect::Type::Upgrade},
            {"radio", Effect::Type::Radio},       {"offer", Effect::Type::Offer}, {"heat", Effect::Type::Heat},
            {"debt", Effect::Type::Debt},         {"clear_heat", Effect::Type::ClearHeat}};
        std::vector<Effect> out;
        for (const std::string& part : split(text(key), ';')) {
            const auto words = split(part, ' ');
            const auto verb = kVerbs.find(words[0]);
            if (verb == kVerbs.end()) {
                fail("unknown effect '" + part + "'");
                continue;
            }
            Effect e{verb->second, {}, 1};
            const bool amountOnly = e.type == Effect::Type::Credits || e.type == Effect::Type::Heat ||
                                    e.type == Effect::Type::Debt || e.type == Effect::Type::ClearHeat;
            size_t next = 1;
            if (!amountOnly && next < words.size()) e.subject = words[next++];
            if (next < words.size() && !toInt(words[next++], e.amount)) fail("bad amount in '" + part + "'");
            if (next != words.size() || (!amountOnly && e.subject.empty())) fail("bad effect '" + part + "'");
            out.push_back(std::move(e));
        }
        return out;
    }

    std::vector<Task> tasks(const char* key) {
        static const std::map<std::string, Task::Type> kVerbs = {
            {"has", Task::Type::Has},         {"upgrade", Task::Type::Upgrade},          {"flag", Task::Type::Flag},
            {"scanned", Task::Type::Scanned}, {"scanned_kind", Task::Type::ScannedKind}, {"on", Task::Type::OnEvent}};
        std::vector<Task> out;
        for (const std::string& part : split(text(key), ';')) {
            const auto words = split(part, ' ');
            const auto verb = kVerbs.find(words[0]);
            Task t;
            if (verb == kVerbs.end() || words.size() < 2 || words.size() > 3 ||
                (words.size() == 3 && (!toInt(words[2], t.count) || t.count < 1))) {
                fail("bad task '" + part + "'");
                continue;
            }
            t.type = verb->second;
            t.subject = words[1];
            out.push_back(std::move(t));
        }
        return out;
    }

    void fail(const std::string& why) { m_errors.push_back("[" + m_name + "] " + why); }

private:
    std::string m_name;
    std::map<std::string, std::string> m_fields;
    std::set<std::string> m_read;
    std::vector<std::string>& m_errors;
};

void checkReferences(const Content& c, std::vector<std::string>& errors) {
    const auto need = [&](bool found, const std::string& where, const std::string& what) {
        if (!found) errors.push_back(where + " refers to unknown " + what);
    };
    std::set<std::string> objectives, flags;
    for (const auto& o : c.objectives) objectives.insert(o.id);

    const auto effects = [&](const std::vector<Effect>& list, const std::string& where) {
        for (const Effect& e : list) {
            switch (e.type) {
            case Effect::Type::Give:
            case Effect::Type::Take: need(c.items.contains(e.subject), where, "item " + e.subject); break;
            case Effect::Type::Standing: need(c.factions.contains(e.subject), where, "faction " + e.subject); break;
            case Effect::Type::Upgrade: need(c.upgrades.contains(e.subject), where, "upgrade " + e.subject); break;
            case Effect::Type::Radio: need(c.radio.contains(e.subject), where, "radio line " + e.subject); break;
            case Effect::Type::Offer: need(c.choices.contains(e.subject), where, "choice " + e.subject); break;
            case Effect::Type::Flag: flags.insert(e.subject); break;
            case Effect::Type::Credits:
            case Effect::Type::Heat:
            case Effect::Type::Debt:
            case Effect::Type::ClearHeat: break;
            }
        }
    };
    effects(c.tuning.start, "tuning");
    for (const auto& o : c.objectives) effects(o.effects, "objective " + o.id);
    for (const auto& [id, i] : c.interactables) {
        effects(i.effects, "interactable " + id);
        need(i.requires_.empty() || c.upgrades.contains(i.requires_), "interactable " + id, "upgrade " + i.requires_);
    }
    std::set<std::string> sites;
    for (const auto& s : c.sites) {
        sites.insert(s.id);
        need(s.scan.empty() || c.scannables.contains(s.scan), "site " + s.id, "scannable " + s.scan);
    }
    for (const auto& [id, i] : c.interactables)
        need(sites.empty() || i.site.empty() || sites.contains(i.site), "interactable " + id, "site " + i.site);
    for (const auto& [id, r] : c.recipes) {
        effects(r.cost, "recipe " + id);
        effects(r.effects, "recipe " + id);
        for (const Effect& e : r.cost) need(e.type == Effect::Type::Take, "recipe " + id, "cost that is not 'take'");
    }
    for (const auto& [id, choice] : c.choices)
        for (const auto& option : choice.options) effects(option.effects, "choice " + id);
    for (const auto& [id, x] : c.jobs) {
        need(c.factions.contains(x.faction), "job " + id, "faction " + x.faction);
        need(x.after.empty() || c.upgrades.contains(x.after), "job " + id, "upgrade " + x.after);
        need(x.goal != Job::Goal::Salvage || sites.empty() || sites.contains(x.target), "job " + id, "site " + x.target);
        effects(x.effects, "job " + id);
    }
    effects(c.station.cleared, "station");
    for (const auto& [id, t] : c.trades) need(c.items.contains(id), "trade " + id, "item " + id);
    for (const auto& [id, x] : c.contracts) {
        need(c.factions.contains(x.faction), "contract " + id, "faction " + x.faction);
        need(x.goal != Contract::Goal::Deliver || c.items.contains(x.target), "contract " + id, "item " + x.target);
        bool kind = false;
        for (const auto& [sid, s] : c.scannables) kind = kind || s.kind == x.target;
        need(x.goal != Contract::Goal::Scan || kind, "contract " + id, "kind " + x.target);
        effects(x.effects, "contract " + id);
    }
    for (const auto& [id, x] : c.crew) {
        const std::string where = "crew " + id;
        need(c.factions.contains(x.faction), where, "faction " + x.faction);
        need(c.radio.contains(id + "_asks"), where, "radio " + id + "_asks");
        need(c.radio.contains(id + "_joins"), where, "radio " + id + "_joins");
        need(x.goal != CrewMember::Goal::Deliver || c.items.contains(x.target), where, "item " + x.target);
        bool kind = false;
        for (const auto& [sid, s] : c.scannables) kind = kind || s.kind == x.target;
        need(x.goal != CrewMember::Goal::Scan || kind, where, "kind " + x.target);
    }
    size_t starters = 0;
    for (const auto& [id, x] : c.ships) {
        starters += x.starter;
        need(x.faction.empty() || c.factions.contains(x.faction), "ship " + id, "faction " + x.faction);
    }
    if (!c.ships.empty() && starters != 1) errors.push_back("exactly one ship is the starter");
    for (const auto& [id, x] : c.services) {
        need(c.factions.contains(x.faction), "service " + id, "faction " + x.faction);
        effects(x.cost, "service " + id);
        effects(x.effects, "service " + id);
        for (const Effect& e : x.cost)
            need(e.type == Effect::Type::Take || e.type == Effect::Type::Credits, "service " + id,
                 "cost that is not 'take' or 'credits'");
    }
    for (const auto& [id, s] : c.scannables)
        need(s.item.empty() || c.items.contains(s.item), "scannable " + id, "item " + s.item);

    std::set<std::string> kinds;
    for (const auto& [id, s] : c.scannables) kinds.insert(s.kind);
    static const std::set<std::string> events = {"entered_atmosphere", "landed",  "took_off",
                                                 "reached_orbit",      "boarded", "disembarked"};
    for (const auto& o : c.objectives) {
        const std::string where = "objective " + o.id;
        for (const auto& a : o.after) need(objectives.contains(a), where, "objective " + a);
        for (const Task& t : o.tasks) {
            switch (t.type) {
            case Task::Type::Has: need(c.items.contains(t.subject), where, "item " + t.subject); break;
            case Task::Type::Upgrade: need(c.upgrades.contains(t.subject), where, "upgrade " + t.subject); break;
            case Task::Type::Flag: need(flags.contains(t.subject), where, "flag " + t.subject); break;
            case Task::Type::Scanned: need(c.scannables.contains(t.subject), where, "scannable " + t.subject); break;
            case Task::Type::ScannedKind: need(kinds.contains(t.subject), where, "kind " + t.subject); break;
            case Task::Type::OnEvent: need(events.contains(t.subject), where, "event " + t.subject); break;
            }
        }
    }

    // An objective that waits for itself could never open.
    std::set<std::string> reachable;
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& o : c.objectives)
            if (!reachable.contains(o.id) &&
                std::all_of(o.after.begin(), o.after.end(), [&](const auto& a) { return reachable.contains(a); }))
                grew = reachable.insert(o.id).second || grew;
    }
    for (const auto& o : c.objectives)
        if (!reachable.contains(o.id)) errors.push_back("objective " + o.id + " can never open");
}

} // namespace

bool Content::offWorld(const std::string& item) const {
    bool found = false;
    for (const auto& [id, s] : scannables) {
        if (s.item != item) continue;
        if (s.world.empty()) return false;
        found = true;
    }
    return found;
}

Result<Content> Content::parse(const std::vector<std::string_view>& files) {
    // section ("type.id") -> field -> value
    std::map<std::string, std::map<std::string, std::string>> sections;
    for (const std::string_view file : files) {
        auto config = Config::parse(file);
        if (!config) return Error{config.error()};
        for (const auto& [key, value] : config->values()) {
            const auto last = key.rfind('.');
            if (last == std::string::npos) return Error{"'" + key + "' is outside any section"};
            if (!sections[key.substr(0, last)].emplace(key.substr(last + 1), value).second)
                return Error{"'" + key + "' is defined twice"};
        }
    }

    Content c;
    std::vector<std::string> errors;
    std::map<i64, HeatLevel> heat;
    for (auto& [name, fields] : sections) {
        const auto dot = name.find('.');
        const std::string type = name.substr(0, dot);
        const std::string id = dot == std::string::npos ? std::string() : name.substr(dot + 1);
        Section s(name, std::move(fields), errors);
        if (type == "tuning") {
            Tuning& t = c.tuning;
            t.cargoCapacity = s.integer("cargo_capacity", t.cargoCapacity);
            t.startCredits = s.integer("start_credits", t.startCredits);
            t.huntedBelow = s.integer("hunted_below", t.huntedBelow);
            t.distrustedBelow = s.integer("distrusted_below", t.distrustedBelow);
            t.trustedFrom = s.integer("trusted_from", t.trustedFrom);
            t.familyFrom = s.integer("family_from", t.familyFrom);
            t.depositCell = s.number("deposit_cell", t.depositCell);
            t.depositMaxSlope = s.number("deposit_max_slope", t.depositMaxSlope);
            t.start = s.effects("start");
            t.wardenSight = s.number("warden_sight", t.wardenSight);
            t.wardenNotice = s.number("warden_notice", t.wardenNotice);
            t.wardenHalfAngle = s.number("warden_half_angle", t.wardenHalfAngle);
            t.wardenDetect = s.number("warden_detect", t.wardenDetect);
            t.wardenWake = s.number("warden_wake", t.wardenWake);
            t.wardenCatch = s.number("warden_catch", t.wardenCatch);
            t.wardenReturn = s.number("warden_return", t.wardenReturn);
            t.airSight = s.number("air_sight", t.airSight);
            t.airSpeed = s.number("air_speed", t.airSpeed);
            t.hunterEvery = s.number("hunter_every", t.hunterEvery);
            t.hunterDistance = s.number("hunter_distance", t.hunterDistance);
            t.hunterSpeed = s.number("hunter_speed", t.hunterSpeed);
            t.trustedBonus = s.number("trusted_bonus", t.trustedBonus);
            t.familyBonus = s.number("family_bonus", t.familyBonus);
            if (t.depositCell < 1.0) s.fail("deposit_cell must be at least 1 metre");
            continue;
        }
        // Choice options are sections of their own: [option.<choice>.<option>]
        if (type == "option") {
            const auto second = id.find('.');
            const std::string choice = id.substr(0, second);
            const std::string option = second == std::string::npos ? std::string() : id.substr(second + 1);
            if (!isId(choice) || !isId(option)) s.fail("an option is named [option.<choice>.<option>]");
            c.choices[choice].options.push_back({option, s.required("label"), s.effects("effects")});
            continue;
        }
        if (!isId(id)) {
            s.fail("ids are lower case letters, digits and _");
            continue;
        }
        if (type == "item") {
            c.items[id] = {s.required("name"), s.integer("bulk", 1), s.integer("story", 0) != 0};
            if (c.items[id].bulk < 0) s.fail("bulk cannot be negative");
        } else if (type == "scannable") {
            Scannable x;
            x.name = s.required("name");
            x.kind = s.required("kind");
            x.range = s.number("range", x.range);
            x.seconds = s.number("seconds", x.seconds);
            x.credits = s.integer("credits", 0);
            x.item = s.text("item");
            x.yield = s.integer("yield", x.item.empty() ? 0 : 1);
            x.density = s.number("density", 0.0);
            x.world = s.text("world");
            x.biomes = s.biomes("biomes", x.world);
            if (!(x.range > 0.0) || !(x.seconds > 0.0)) s.fail("range and seconds must be positive");
            c.scannables[id] = std::move(x);
        } else if (type == "faction") {
            c.factions[id] = {s.required("name"), s.integer("start", 0)};
        } else if (type == "objective") {
            c.objectives.push_back({id, s.required("title"), s.text("hint"), s.integer("order", 0), s.list("after"),
                                    s.tasks("tasks"), s.effects("effects")});
            if (c.objectives.back().tasks.empty()) s.fail("needs 'tasks'");
        } else if (type == "interactable") {
            c.interactables[id] = {s.required("prompt"), s.text("site"), s.text("requires"), s.effects("effects")};
        } else if (type == "site") {
            Site x;
            x.id = id;
            x.order = s.integer("order", 0);
            x.name = s.required("name");
            x.model = s.text("model");
            x.scan = s.text("scan");
            x.biomes = s.biomes("biomes");
            x.minElevation = s.number("min_elevation", x.minElevation);
            x.maxElevation = s.number("max_elevation", x.maxElevation);
            x.maxSlope = s.number("max_slope", x.maxSlope);
            x.minDistance = s.number("min_distance", x.minDistance);
            x.maxDistance = s.number("max_distance", x.maxDistance);
            x.minSpacing = s.number("min_spacing", x.minSpacing);
            x.padRadius = s.number("pad_radius", x.padRadius);
            x.view = s.integer("view", 0) != 0;
            x.wardens = s.integer("wardens", 0);
            if (x.wardens < 0 || (x.wardens > 0 && x.model.empty())) s.fail("wardens need a model to stand by");
            if (!(x.padRadius > 0.0)) s.fail("pad_radius must be positive");
            c.sites.push_back(std::move(x));
        } else if (type == "recipe") {
            c.recipes[id] = {s.required("name"), s.effects("cost"), s.effects("effects")};
        } else if (type == "service") {
            static const std::map<std::string, int> kStanding = {
                {"hunted", 0}, {"distrusted", 1}, {"neutral", 2}, {"trusted", 3}, {"family", 4}};
            const auto standing = [&](const char* key, const char* fallback) {
                const std::string word = s.text(key);
                const auto found = kStanding.find(word.empty() ? fallback : word);
                if (found != kStanding.end()) return found->second;
                s.fail("unknown standing '" + word + "'");
                return 0;
            };
            Service x;
            x.faction = s.required("faction");
            x.label = s.required("label");
            const std::string where = s.text("where");
            if (where == "chased")
                x.where = Service::Where::Chased;
            else if (!where.empty() && where != "ship")
                s.fail("where is ship or chased");
            x.atLeast = standing("at_least", "neutral");
            x.atMost = standing("at_most", "family");
            x.cost = s.effects("cost");
            x.effects = s.effects("effects");
            c.services[id] = std::move(x);
        } else if (type == "job") {
            Job x;
            x.faction = s.required("faction");
            x.label = s.required("label");
            x.after = s.text("after");
            const auto words = split(s.required("goal"), ' ');
            if (words.size() >= 2 && words.size() <= 3 && (words[0] == "salvage" || words[0] == "scan")) {
                x.goal = words[0] == "salvage" ? Job::Goal::Salvage : Job::Goal::Scan;
                x.target = words[1];
                if (words.size() == 3 && (!toInt(words[2], x.count) || x.count < 1)) s.fail("bad count in goal");
            } else {
                s.fail("goal is 'salvage <site>' or 'scan <kind> [count]'");
            }
            x.heat = s.integer("heat", 0);
            x.effects = s.effects("effects");
            c.jobs[id] = std::move(x);
        } else if (type == "station") {
            if (!c.station.name.empty()) s.fail("there is only one station");
            Station& x = c.station;
            x.name = s.required("name");
            x.opens = s.text("opens");
            x.marketSeconds = s.number("market_seconds", x.marketSeconds);
            x.boardSize = s.integer("board_size", x.boardSize);
            x.sizes = s.integer("sizes", x.sizes);
            x.payment = s.integer("payment", x.payment);
            x.cleared = s.effects("cleared");
            if (!(x.marketSeconds >= 1.0) || x.boardSize < 1 || x.sizes < 1 || x.payment < 1)
                s.fail("market_seconds, board_size, sizes and payment must be at least 1");
        } else if (type == "ship") {
            ShipType x;
            x.name = s.required("name");
            x.about = s.text("about");
            x.model = s.required("model");
            x.starter = s.integer("starter", 0) != 0;
            x.faction = x.starter ? s.text("faction") : s.required("faction");
            x.price = s.integer("price", 0);
            x.cargo = s.integer("cargo", 0);
            x.speed = s.number("speed", x.speed);
            x.armour = s.number("armour", x.armour);
            if (x.price < 0 || x.cargo < 0 || !(x.speed > 0.0) || !(x.armour > 0.0) || (!x.starter && x.price < 1))
                s.fail("bad price, cargo, speed or armour");
            c.ships[id] = std::move(x);
        } else if (type == "crew") {
            CrewMember x;
            x.name = s.required("name");
            x.role = s.required("role");
            x.faction = s.required("faction");
            x.perk = s.required("perk");
            const auto words = split(s.required("goal"), ' ');
            if (words.size() == 3 && (words[0] == "deliver" || words[0] == "scan") && toInt(words[2], x.count) &&
                x.count >= 1) {
                x.goal = words[0] == "deliver" ? CrewMember::Goal::Deliver : CrewMember::Goal::Scan;
                x.target = words[1];
            } else if (words.size() == 2 && words[0] == "pay" && toInt(words[1], x.count) && x.count >= 1) {
                x.goal = CrewMember::Goal::Pay;
            } else {
                s.fail("goal is 'deliver <item> <count>', 'scan <kind> <count>' or 'pay <credits>'");
            }
            x.scanRange = s.number("scan_range", x.scanRange);
            x.speed = s.number("speed", x.speed);
            x.escape = s.number("escape", x.escape);
            x.cargo = s.integer("cargo", 0);
            if (!(x.scanRange > 0.0) || !(x.speed > 0.0) || !(x.escape > 0.0) || x.cargo < 0) s.fail("bad perk");
            c.crew[id] = std::move(x);
        } else if (type == "trade") {
            const Trade x{s.integer("price", 0), s.integer("swing", 0), s.integer("lot", 1)};
            if (x.price < 1 || x.swing < 0 || x.swing > 90 || x.lot < 1) s.fail("bad price, swing or lot");
            c.trades[id] = x;
        } else if (type == "contract") {
            Contract x;
            x.faction = s.required("faction");
            x.label = s.required("label");
            const auto words = split(s.required("goal"), ' ');
            if (words.size() == 3 && (words[0] == "deliver" || words[0] == "scan") && toInt(words[2], x.count) &&
                x.count >= 1) {
                x.goal = words[0] == "deliver" ? Contract::Goal::Deliver : Contract::Goal::Scan;
                x.target = words[1];
            } else {
                s.fail("goal is 'deliver <item> <count>' or 'scan <kind> <count>'");
            }
            x.effects = s.effects("effects");
            c.contracts[id] = std::move(x);
        } else if (type == "choice") {
            c.choices[id].prompt = s.required("prompt");
        } else if (type == "radio") {
            c.radio[id] = {s.required("speaker"), s.required("text")};
        } else if (type == "upgrade") {
            c.upgrades[id] = s.required("name");
        } else if (type == "heat") {
            static const std::map<std::string, HeatLevel::Escape> kEscape = {{"unseen", HeatLevel::Escape::Unseen},
                                                                             {"hidden", HeatLevel::Escape::Hidden},
                                                                             {"distance", HeatLevel::Escape::Distance}};
            i64 level = 0;
            const auto escape = kEscape.find(s.required("escape"));
            if (!toInt(id, level) || level < 1 || escape == kEscape.end()) {
                s.fail("a heat level is [heat.N] with escape = unseen, hidden or distance");
                continue;
            }
            heat[level] = {escape->second,        s.number("seconds", 10.0), s.number("distance", 0.0),
                           s.number("speed", 5.0), s.integer("drones", 0),     s.integer("air", 0) != 0};
        } else {
            s.fail("unknown kind of section");
        }
    }
    for (const auto& [level, h] : heat) {
        if (level != static_cast<i64>(c.heat.size()) + 1) errors.push_back("heat levels must be 1, 2, 3 ...");
        c.heat.push_back(h);
    }
    for (const auto& [id, choice] : c.choices)
        if (choice.prompt.empty() || choice.options.size() < 2)
            errors.push_back("choice " + id + " needs a prompt and two options");
    std::stable_sort(c.objectives.begin(), c.objectives.end(),
                     [](const Objective& a, const Objective& b) { return a.order < b.order; });
    std::stable_sort(c.sites.begin(), c.sites.end(), [](const Site& a, const Site& b) { return a.order < b.order; });
    checkReferences(c, errors);
    if (!errors.empty()) {
        std::string all;
        for (const auto& e : errors) all += (all.empty() ? "" : "; ") + e;
        return Error{all};
    }
    return c;
}

Result<Content> Content::load(const std::string& directory) {
    std::error_code ec;
    std::vector<std::string> paths;
    for (const auto& entry : std::filesystem::directory_iterator(directory, ec))
        if (entry.path().extension() == ".ini") paths.push_back(entry.path().string());
    if (ec || paths.empty()) return Error{"no game data in " + directory};
    std::sort(paths.begin(), paths.end());
    std::vector<std::string> texts;
    for (const auto& path : paths) {
        auto text = readTextFile(path);
        if (!text) return Error{text.error()};
        texts.push_back(std::move(*text));
    }
    return parse({texts.begin(), texts.end()});
}

} // namespace exo::gameplay
