#include "logic/StoryDirector.h"
#include "logic/DataStore.h"
#include "logic/SessionShared.h"
#include <algorithm>
#include <cmath>

using namespace session_detail;

void StoryDirector::reset() {
    flags_ = StoryFlags{};
    contactHour_ = 0;
    braced_.assign(world_.bracePoints().size(), false);
    lit_.assign(world_.lightMounts().size(), false);
    padCleared_.assign(world_.padDebris().size(), false);
}

int StoryDirector::lightsPlaced() const { return static_cast<int>(std::count(lit_.begin(), lit_.end(), true)); }

void StoryDirector::checkActs() {
    if (!flags_.act3 && flags_.contact && clock_.hour() >= GameClock::ACT3_HOUR) {
        flags_.act3 = true;
        cb_.emit(EventType::ActBanner, "ACT 3", Tone::Info, 0, "HOLDING ON");
        cb_.narrate.say("maya_act3", {});
        cb_.emit(EventType::SaveGame, "", Tone::Info, 0, "");
    }
}

void StoryDirector::statusReport(int hour) {
    int target = reportTarget();
    float health = colony_.colonyHealth();
    bool met = health >= target;
    if (hour == GameClock::REPORT_HOURS[0]) {
        flags_.report32 = true;
        flags_.report32Met = met;
    } else {
        flags_.report56 = true;
        flags_.report56Met = met;
    }
    cb_.narrate.toast("STATUS REPORT - HOUR " + std::to_string(hour));
    if (met) cb_.narrate.say("voss_report_ok", {fmt0(health), std::to_string(target)});
    else cb_.narrate.say(hour == GameClock::REPORT_HOURS[0] ? "voss_report_fail_32" : "voss_report_fail_56", {fmt0(health), std::to_string(target)});
    if (met && hour == GameClock::REPORT_HOURS[1] && !world_.gateOpen()) {   // a good report opens the landing zone early
        world_.openGate();
        cb_.narrate.toast("LANDING ZONE GATE OPEN");
        cb_.narrate.say("voss_gate_early", {});
    }
}

void StoryDirector::stormHits() {
    colony_.setStorm(true);
    cb_.emit(EventType::Storm, "start", Tone::Info, 0, "");
    cb_.emit(EventType::Shake, "", Tone::Info, 0, "");
    cb_.narrate.sound("crash");
    cb_.narrate.toast("THE STORM HITS");
    int bracesUp = static_cast<int>(std::count(braced_.begin(), braced_.end(), true));
    std::vector<std::string> broken;
    if (bracesUp < 2) {
        for (const char* id : {"heater", "purifier"})
            if (colony_.system(id)->built()) {
                colony_.damage(id);
                broken.push_back(colony_.system(id)->name());
            }
        if (outside()) cb_.hurtKiran(bal_.get("storm_debris_damage"), "Storm debris hit Kiran outside.");
    }
    if (colony_.system("greenhouse")->built() && !flags_.greenhouseCovered) {
        colony_.damage("greenhouse");
        colony_.setGreenhouseGrow(0);
        broken.push_back("GREENHOUSE");
    }
    if (flags_.reactorOn) {
        cb_.narrate.say("storm_reactor", {});
    } else if (colony_.battery() >= bal_.get("battery_safe_level")) {
        cb_.narrate.say("storm_batteries", {});
    } else {
        colony_.setMainPowerOut(true);
        cb_.recomputeUnits();
        cb_.narrate.say("storm_dark", {});
    }
    if (!broken.empty()) cb_.narrate.say("storm_damage", {joinList(broken)});
}

void StoryDirector::stormEnds() {
    colony_.setStorm(false);
    flags_.stormPassed = true;
    cb_.emit(EventType::Storm, "end", Tone::Info, 0, "");
    cb_.narrate.toast("THE STORM HAS PASSED");
    cb_.narrate.say("storm_ends", {});
}

void StoryDirector::restorePower() {
    stock_.takeItem("Power cell");
    colony_.setPowered(true);
    cb_.recomputeUnits();
    clock_.setRunning(true);
    cb_.narrate.sound("hum");
    cb_.emit(EventType::Flash, "core", Tone::Info, 0, "");
    cb_.narrate.toast("POWER RESTORED - CLOCK STARTED");
    cb_.narrate.say("maya_lights", {});
    cb_.narrate.say("elena_medical_too", {});
    cb_.narrate.say("maya_beacon", {});
}

void StoryDirector::sealLeak(bool byKiran) {
    colony_.setLeakSealed(true);
    cb_.addTrust(1, !byKiran);
    cb_.narrate.sound("ok");
    cb_.narrate.toast("LEAK SEALED");
    if (byKiran) {
        stock_.takeItem("Sealant");
        if (colony_.crew()[1].idle()) dialogue_.sayOnce("hint_arjun");
    }
}

void StoryDirector::buildTransmitter(bool byKiran) {
    for (const char* n : {"Antenna dish", "Amplifier", "Large power cell"}) stock_.takeItem(n);
    stock_.addScrap(-2);
    colony_.build("comms");
    colony_.setTransmitter(0);
    cb_.addTrust(2, !byKiran);
    if (byKiran) dialogue_.sayOnce("hint_maya");
    cb_.narrate.sound("ok");
    cb_.narrate.toast("TRANSMITTER BUILT");
    cb_.narrate.say("maya_tx_built", {});
}

void StoryDirector::freeHana() {
    CrewMember& hana = colony_.crew()[3];
    hana.setState(CrewState::Following);
    player_.trail().clear();
    for (const IVec& d : world_.debris()) world_.clearSolid(d.x, d.y);
    cb_.narrate.sound("ok");
    cb_.narrate.toast("HANA FOUND");
    cb_.narrate.say("hana_found1", {});
    cb_.narrate.say("hana_found2", {});
}

void StoryDirector::deliverHana() {
    CrewMember& hana = colony_.crew()[3];
    hana.setState(CrewState::Injured);
    hana.moveTo({58, 29});
    cb_.narrate.sound("ok");
    cb_.narrate.toast("HANA IN MEDICAL");
    cb_.narrate.say("elena_bed", {});
}

void StoryDirector::giveKit() {
    stock_.takeItem("Trauma kit");
    colony_.setKitGiven(true);
    cb_.narrate.sound("ok");
    cb_.narrate.toast("HANA STABILIZING");
    cb_.narrate.say(colony_.isOn("medical") ? "elena_kit_ok" : "elena_kit_dark", {});
}

void StoryDirector::placeAntenna() {
    player_.carry().remove("Transmitter");
    flags_.antenna = true;
    cb_.narrate.sound("ok");
    cb_.narrate.toast("ANTENNA SET UP");
    int w = clock_.nextWindow();
    cb_.narrate.say("maya_antenna_up", {std::to_string(w ? w : 24)});
}

void StoryDirector::waitForWindow() {
    int w = clock_.nextWindow();
    if (!w) {
        cb_.narrate.message("No windows left.", Tone::Bad);
        return;
    }
    int hours = std::max(1, static_cast<int>(std::ceil(w - clock_.hour())));
    float cost = hours * bal_.get("wait_suit_per_hour");
    // keep enough air to walk home afterwards: estimate the trip from the real path to the base door
    float reserve = 0;
    if (outside()) {
        auto home = pathfinder_.find(player_.tile(), {IVec{49, 42}, IVec{50, 42}}, [this](IVec a, IVec b) { return cb_.canMove(a, b); });
        reserve = (home ? home->size() : 120) * bal_.get("suit_step_cost") * 2.0f + 5.0f;   // steps plus zone entries on the way back
    }
    if (outside() && player_.suit() - cost < reserve) {
        cb_.narrate.message("Waiting " + std::to_string(hours) + "h costs " + fmt0(cost) + " air and you need " + fmt0(reserve) + " to get home. Wait inside.", Tone::Bad);
        cb_.narrate.sound("buzz");
        return;
    }
    if (outside()) player_.setSuit(player_.suit() - cost);
    for (int h : clock_.skipTo(w + 0.02f)) {
        cb_.tickHour(h);
        if (cb_.ended()) return;
    }
    cb_.narrate.toast("WAITED " + std::to_string(hours) + "H");
}

void StoryDirector::contactMade() {
    int w = clock_.openWindow();
    if (!w) w = 24;
    flags_.contact = true;
    contactHour_ = w;
    cb_.narrate.toast("HALCYON ANSWERS");
    cb_.narrate.say("maya_hear", {});
    cb_.narrate.say("voss_" + std::to_string(w), {});
    if (w == 24) cb_.narrate.say("maya_memorial", {});
    cb_.narrate.say("voss_final", {});
    if (w == 8) cb_.narrate.say("voss_pod_promise", {});
    checkActs();
}

void StoryDirector::openPod() {
    flags_.podOpened = true;
    stock_.addCargo("Medical stock");
    player_.setSuitMax(125);
    player_.setSuit(player_.suit() + 25);
    colony_.addBattery(40);
    cb_.narrate.sound("pick");
    cb_.narrate.toast("SUPPLY POD OPENED");
    cb_.narrate.say("ins_pod_open", {});
}

void StoryDirector::buildPurifier(bool byKiran) {
    stock_.addIce(-3);
    stock_.addScrap(-2);
    stock_.addCables(-1);
    colony_.build("purifier");
    cb_.addTrust(1, !byKiran);
    cb_.narrate.sound("ok");
    cb_.narrate.toast("PURIFIER BUILT");
    cb_.narrate.say("arjun_purifier_done", {});
}

void StoryDirector::buildGreenhouse(bool byKiran) {
    stock_.takeItem("Seeds");
    stock_.addScrap(-2);
    stock_.addCables(-1);
    colony_.build("greenhouse");
    colony_.setGreenhouseGrow(0);
    cb_.addTrust(1, !byKiran);
    cb_.narrate.sound("ok");
    cb_.narrate.toast("GREENHOUSE PLANTED");
    cb_.narrate.say("elena_greenhouse_done", {});
}

void StoryDirector::coverGreenhouse(bool byKiran) {
    flags_.greenhouseCovered = true;
    cb_.addTrust(2, !byKiran);
    cb_.narrate.sound("ok");
    cb_.narrate.toast("GREENHOUSE COVERED");
}

void StoryDirector::placeBrace(int index, bool byKiran) {
    if (byKiran) stock_.addScrap(-2);
    braced_[index] = true;
    cb_.addTrust(2, !byKiran);
    cb_.narrate.sound("ok");
    cb_.narrate.toast("BRACES " + std::to_string(std::count(braced_.begin(), braced_.end(), true)) + "/2");
}

void StoryDirector::installCoil() {
    stock_.takeItem("Generator coil");
    flags_.coilInstalled = true;
    cb_.recomputeUnits();
    cb_.narrate.sound("hum");
    cb_.emit(EventType::Flash, "core", Tone::Info, 0, "");
    cb_.narrate.toast("+2 POWER UNITS");
    cb_.narrate.say("arjun_coil", {});
}

void StoryDirector::restartReactor(const std::string& byWho) {
    if (byWho == "kiran") {
        cb_.hurtKiran(bal_.get("reactor_damage"), "Radiation from the reactor.");
        cb_.addTrust(3, false);
        if (cb_.ended()) return;
    }
    flags_.reactorOn = true;
    colony_.setMainPowerOut(false);
    cb_.recomputeUnits();
    cb_.narrate.sound("hum");
    cb_.emit(EventType::Flash, "core", Tone::Info, 0, "");
    cb_.narrate.toast("REACTOR ONLINE - POWER RESTORED");
    cb_.narrate.say("reactor_back", {});
}

void StoryDirector::repairNext(bool byKiran) {
    if (colony_.damaged().empty()) return;
    std::string id = *colony_.damaged().begin();
    colony_.repair(id);
    cb_.addTrust(1, !byKiran);
    cb_.narrate.sound("ok");
    cb_.narrate.toast(colony_.system(id)->name() + " REPAIRED");
}

void StoryDirector::buildBeacon() {
    stock_.takeItem("Nav computer");
    stock_.addScrap(-3);
    stock_.addCables(-2);
    colony_.build("beacon");
    cb_.narrate.sound("hum");
    cb_.narrate.toast("BEACON BUILT");
    cb_.narrate.say("beacon_built", {});
}
