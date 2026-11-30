#pragma once
#include "logic/Colony.h"
#include "logic/Dialogue.h"
#include "logic/GameClock.h"
#include "logic/Pathfinder.h"
#include "logic/Player.h"
#include "logic/Stockpile.h"
#include "logic/World.h"
#include <functional>
#include <string>
#include <vector>

class DataStore;

// What's happened in the story so far: every one-shot beat, told through flags set once and never
// cleared (the bit order here is also the save-file bit order -- see SessionSave.cpp).
struct StoryFlags {
    bool oxygenOnce = false, sealantTaken = false, transmitterTaken = false, antenna = false, contact = false;
    bool generator = false, suitWarned = false, healthWarned = false;
    bool act3 = false, act4 = false;
    bool podLanded = false, podOpened = false;
    bool purifierOnce = false, hatchCut = false, coilInstalled = false;
    bool greenhouseCovered = false, firstMeal = false, reactorOn = false;
    bool stormWarned = false, stormPassed = false;
    bool report32 = false, report32Met = false, report56 = false, report56Met = false;
    bool shuttleGuided = false, hanaPlotted = false, grace = false;
    bool waterReserve = false;   // the Storage water barrels, opened once
};

// Second slice of the Session split: the story's progress (StoryFlags, when HALCYON answered, which
// braces/lights/pad-debris are done) and the beats that advance it. tickHour() (deciding *when* to call
// these), endGame()/finishRescue() and ended_/summary_ (run-lifecycle state read everywhere) stay on
// Session; StoryDirector only does the telling, not the scheduling or the ending.
class StoryDirector {
public:
    struct Callbacks {
        Narrator narrate;   // sound/toast/message/say, reused from Stockpile.h
        std::function<void(EventType, const std::string&, Tone, int, const std::string&)> emit;
        std::function<void()> recomputeUnits;
        std::function<void(int, bool)> addTrust;
        std::function<void(float, const std::string&)> hurtKiran;
        std::function<bool(IVec, IVec)> canMove;
        std::function<void(int)> tickHour;
        std::function<bool()> ended;
    };

    StoryDirector(Colony& colony, World& world, Player& player, GameClock& clock, Pathfinder& pathfinder,
                  Stockpile& stock, DialogueQueue& dialogue, const Balance& balance, Callbacks cb)
        : colony_(colony), world_(world), player_(player), clock_(clock), pathfinder_(pathfinder),
          stock_(stock), dialogue_(dialogue), bal_(balance), cb_(std::move(cb)) {}

    void reset();

    StoryFlags& flags() { return flags_; }
    const StoryFlags& flags() const { return flags_; }
    int contactHour() const { return contactHour_; }
    void setContactHour(int h) { contactHour_ = h; }
    std::vector<bool>& braces() { return braced_; }
    const std::vector<bool>& braces() const { return braced_; }
    std::vector<bool>& lights() { return lit_; }
    const std::vector<bool>& lights() const { return lit_; }
    std::vector<bool>& padCleared() { return padCleared_; }
    const std::vector<bool>& padCleared() const { return padCleared_; }
    int lightsPlaced() const;
    int stormWarningHour() const { return flags_.report32 && !flags_.report32Met ? 47 : 44; }
    int reportTarget() const { return contactHour_ == 8 ? 40 : contactHour_ == 16 ? 50 : 60; }

    void checkActs();
    void statusReport(int hour);
    void stormHits();
    void stormEnds();
    void restorePower();
    void sealLeak(bool byKiran);
    void buildTransmitter(bool byKiran);
    void freeHana();
    void deliverHana();
    void giveKit();
    void placeAntenna();
    void waitForWindow();
    void contactMade();
    void openPod();
    void buildPurifier(bool byKiran);
    void buildGreenhouse(bool byKiran);
    void coverGreenhouse(bool byKiran);
    void placeBrace(int index, bool byKiran);
    void installCoil();
    void restartReactor(const std::string& byWho);
    void repairNext(bool byKiran);
    void buildBeacon();

private:
    bool outside() const { return world_.roomAt(player_.tile().x, player_.tile().y) == "out"; }

    Colony& colony_;
    World& world_;
    Player& player_;
    GameClock& clock_;
    Pathfinder& pathfinder_;
    Stockpile& stock_;
    DialogueQueue& dialogue_;
    const Balance& bal_;
    Callbacks cb_;
    StoryFlags flags_;
    int contactHour_ = 0;
    std::vector<bool> braced_, lit_, padCleared_;
};
