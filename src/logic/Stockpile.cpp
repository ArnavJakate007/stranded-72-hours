#include "logic/Stockpile.h"
#include "logic/DataStore.h"
#include "logic/SessionShared.h"

using namespace session_detail;

void Stockpile::reset() {
    items_.clear();
    for (const Spawn& s : kSpawns) items_.push_back({s.name, {s.x, s.y}, false});
    cargo_.clear();
    tools_.clear();
    story_.clear();
    scrap_ = cables_ = ice_ = 0;
}

bool Stockpile::has(const std::string& item) const {
    auto it = cargo_.find(item);
    return player_.carry().contains(item) || (it != cargo_.end() && it->second > 0);
}

bool Stockpile::takeItem(const std::string& name) {
    if (player_.carry().remove(name)) return true;
    auto it = cargo_.find(name);
    if (it != cargo_.end() && it->second > 0) {
        --it->second;
        return true;
    }
    return false;
}

std::optional<IVec> Stockpile::itemTile(const std::string& name) const {
    std::optional<IVec> best;
    int bestD = 1 << 30;
    for (const WorldItem& it : items_)
        if (it.name == name && !it.taken && manhattan(it.tile, player_.tile()) < bestD) {
            bestD = manhattan(it.tile, player_.tile());
            best = it.tile;
        }
    return best;
}

bool Stockpile::heavyLoad() const {
    for (const std::string& n : player_.carry().items())
        if (data_.items.isHeavy(n)) return true;
    return false;
}

std::optional<IVec> Stockpile::materialTarget(int scrapNeed, int cableNeed, std::optional<IVec> fallback) const {
    if (scrap_ < scrapNeed) if (auto t = itemTile("Scrap")) return t;
    if (cables_ < cableNeed) if (auto t = itemTile("Cables")) return t;
    return fallback;
}

void Stockpile::pickup(WorldItem& it) {
    if (it.name == "Scrap" || it.name == "Cables" || it.name == "Ice") {
        (it.name == "Scrap" ? scrap_ : it.name == "Cables" ? cables_ : ice_)++;
        it.taken = true;
        narrate_.sound("pick");
        narrate_.toast("+1 " + it.name);
        return;
    }
    if (it.name == "Thermal layer") {
        tools_.insert(it.name);
        it.taken = true;
        narrate_.sound("pick");
        narrate_.toast("GOT THERMAL LAYER");
        narrate_.message("No more cold damage in deep zones.", Tone::Good);
        return;
    }
    if (it.name == "Flight log" || it.name == "Flight recorder") {
        story_.insert(it.name);
        it.taken = true;
        narrate_.sound("pick");
        narrate_.toast("FOUND: " + it.name);
        narrate_.say(it.name == "Flight log" ? "ins_flight_log" : "ins_flight_recorder", {});
        return;
    }
    if (!player_.carry().add(it.name)) {
        int need = player_.carry().sizeOf(it.name);
        narrate_.message("Hands full: " + it.name + " needs " + std::to_string(need) + " slot" + (need > 1 ? "s" : "") + ". Walk into the base to store items.", Tone::Bad);
        narrate_.sound("buzz");
        return;
    }
    it.taken = true;
    narrate_.sound("pick");
    narrate_.toast("GOT " + it.name);
    if (data_.items.isHeavy(it.name)) narrate_.message("Heavy part: you walk slower.", Tone::Warn);
}
