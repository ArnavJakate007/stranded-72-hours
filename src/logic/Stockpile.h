#pragma once
#include "logic/Player.h"
#include "logic/Types.h"
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

class DataStore;

// An item lying in the world, not yet picked up.
struct WorldItem {
    std::string name;
    IVec tile;
    bool taken = false;
};

// The toast/sound/dialogue lines Stockpile fires while picking things up. The logic never draws
// or plays sound itself (NFR-12); these callbacks are how Stockpile reaches the display side
// without depending on Session.
struct Narrator {
    std::function<void(const std::string&)> sound;
    std::function<void(const std::string&)> toast;
    std::function<void(const std::string&, Tone)> message;
    std::function<void(const std::string&, const std::vector<std::string>&)> say;   // queues a dialogue line by id, with optional substitution args
};

// What Kiran has collected and where everything else still is: scrap/cables/ice counters, tools,
// story items, base cargo, and the world's item list. First slice of the Session split.
class Stockpile {
public:
    Stockpile(const DataStore& data, Player& player, Narrator narrate)
        : data_(data), player_(player), narrate_(std::move(narrate)) {}

    void reset();

    bool has(const std::string& item) const;
    bool takeItem(const std::string& name);
    std::optional<IVec> itemTile(const std::string& name) const;
    void pickup(WorldItem& it);
    bool heavyLoad() const;
    std::optional<IVec> materialTarget(int scrapNeed, int cableNeed, std::optional<IVec> fallback) const;

    int scrap() const { return scrap_; }
    void addScrap(int delta) { scrap_ += delta; }
    int cables() const { return cables_; }
    void addCables(int delta) { cables_ += delta; }
    int ice() const { return ice_; }
    void addIce(int delta) { ice_ += delta; }
    bool hasTool(const std::string& t) const { return tools_.count(t) > 0; }
    void addTool(const std::string& t) { tools_.insert(t); }
    const std::set<std::string>& tools() const { return tools_; }
    const std::set<std::string>& storyItems() const { return story_; }
    void addStoryItem(const std::string& s) { story_.insert(s); }
    const std::map<std::string, int>& cargo() const { return cargo_; }
    void addCargo(const std::string& name, int n = 1) { cargo_[name] += n; }
    std::vector<WorldItem>& items() { return items_; }
    const std::vector<WorldItem>& items() const { return items_; }

private:
    const DataStore& data_;
    Player& player_;
    Narrator narrate_;
    std::vector<WorldItem> items_;
    std::map<std::string, int> cargo_;
    std::set<std::string> tools_, story_;
    int scrap_ = 0, cables_ = 0, ice_ = 0;
};
