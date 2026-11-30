// Session: the hourly story beats and the endings (the story actions themselves live in StoryDirector)
#include "logic/PowerException.h"
#include "logic/Session.h"
#include "logic/SessionShared.h"
#include <algorithm>
#include <cmath>

using namespace session_detail;

// ---------------------------------------------------------------- hours

void Session::tickHour(int h) {
    HourReport rep = colony_.tickHour();
    for (const std::string& b : rep.barsTurnedCritical) {
        sound("alarm");
        say("elena_critical", {b});
    }
    if (rep.transmitterFull && !story_.flags().contact) say("maya_tx_full");
    for (const std::string& n : rep.deaths) {
        sound("alarm");
        say("elena_lost", {n});
        if (n == "Hana") player_.trail().clear();
    }
    for (const auto& job : rep.jobsDone)
        if (CrewMember* c = colony_.crewById(job.first)) jobFinished(*c, job.second);
    if (rep.hanaRecovered) say("hana_recovered");
    // warn once when anyone gets weak, before the low bars quietly kill them
    for (const CrewMember& c : colony_.crew()) {
        if (!c.alive() || c.state() == CrewState::Missing) continue;
        if (c.hp() < 30 && !weakWarned_.count(c.id())) {
            weakWarned_.insert(c.id());
            sound("alarm");
            say("elena_weak", {c.name()});
        } else if (c.hp() >= 45) {
            weakWarned_.erase(c.id());
        }
    }
    if (rep.collapse) {
        endGame("F3");
        return;
    }
    // Kiran rests in the base
    if (!outside()) player_.setHealth(player_.health() + (colony_.isOn("medical") ? bal_.get("kiran_heal") : 1.0f));
    if (player_.health() > 40) story_.flags().healthWarned = false;
    if (colony_.isOn("greenhouse") && colony_.greenhouseGrow() == bal_.geti("greenhouse_grow_hours") + 1 && !story_.flags().firstMeal) {
        story_.flags().firstMeal = true;
        say("elena_first_meal");
    }

    if (hana().state() == CrewState::Missing && h == 6) say("maya_hana_weak");
    if (h == GameClock::ACT2_HOUR) {
        emit(EventType::ActBanner, "ACT 2", Tone::Info, 0, "THE SIGNAL");
        say("maya_act2");
        emit(EventType::SaveGame);
    }
    if (h == 20 && story_.contactHour() == 8 && !story_.flags().podLanded) {
        story_.flags().podLanded = true;
        world_.setSolidName(World::POD.x, World::POD.y, "Supply Pod");
        emit(EventType::Shake);
        sound("crash");
        say("maya_pod");
    }
    if (!story_.flags().contact && (h == 8 || h == 16 || h == 24)) {
        toast("SIGNAL WINDOW OPEN - HOUR " + std::to_string(h));
        say(story_.flags().antenna ? "maya_window_up" : "maya_window_none");
    } else if ((h == 8 + GameClock::WINDOW_LENGTH || h == 16 + GameClock::WINDOW_LENGTH || h == 24 + GameClock::WINDOW_LENGTH) && !story_.flags().contact) {
        toast("WINDOW CLOSED");
    } else {
        toast("HOUR " + std::to_string(h));
    }
    if (h >= GameClock::CONTACT_DEADLINE + GameClock::WINDOW_LENGTH && !story_.flags().contact) {
        endGame("F1");
        return;
    }
    if (h == GameClock::REPORT_HOURS[0] || h == GameClock::REPORT_HOURS[1]) story_.statusReport(h);
    // four hours before each report, Maya says where the colony stands against HALCYON's target
    if (story_.flags().contact && (h == GameClock::REPORT_HOURS[0] - 4 || h == GameClock::REPORT_HOURS[1] - 4)) {
        float health = colony_.colonyHealth();
        say(health >= reportTarget() ? "maya_report_soon_ok" : "maya_report_soon_low",
            {std::to_string(h + 4), fmt0(health), std::to_string(reportTarget())});
    }
    // a nudge toward the Truth Epilogue
    if (story_.flags().contact && h == 30 && !stock_.storyItems().count("Flight recorder"))
        say(hana().alive() && hana().state() != CrewState::Missing ? "hana_recorder" : "maya_recorder");
    // autosave every 4 game hours (the menu's Continue and the end screen's Load last save use it)
    // only when it is safe: Kiran inside, Hana not trailing behind him, no storm raging
    if (h % 4 == 0) autosaveDue_ = true;
    if (autosaveDue_ && !ended_ && !colony_.storm() && !outside() && hana().state() != CrewState::Following) {
        autosaveDue_ = false;
        emit(EventType::SaveGame);
        toast("AUTOSAVED");
    }
    if (story_.flags().contact && h == stormWarningHour() && !story_.flags().stormWarned) {
        story_.flags().stormWarned = true;
        sound("alarm");
        toast("STORM WARNING");
        say("voss_storm_warning", {std::to_string(GameClock::STORM_HOUR - h)});
        say("arjun_storm_prep");
        emit(EventType::Storm, "warning");
    }
    if (story_.flags().contact && h == GameClock::STORM_HOUR) story_.stormHits();
    if (story_.flags().contact && h == GameClock::STORM_END) story_.stormEnds();
    if (story_.flags().contact && h == GameClock::ACT4_HOUR) {
        story_.flags().act4 = true;
        world_.openGate();
        emit(EventType::ActBanner, "ACT 4", Tone::Info, 0, "THE LIGHT");
        say("maya_act4");
        emit(EventType::SaveGame);
    }
    if (story_.flags().contact && h == 70) {
        say("voss_descent");
        say(hanaCanGuide() ? "hana_guide" : "maya_no_pilot");
    }
    if (story_.flags().contact && h >= GameClock::SHUTTLE_HOUR) {
        if (colony_.isOn("beacon")) {
            finishRescue();
        } else if (h == GameClock::SHUTTLE_HOUR && story_.flags().report56Met) {
            story_.flags().grace = true;
            sound("alarm");
            say("voss_grace");
        } else if (h >= GameClock::SHUTTLE_HOUR + (story_.flags().grace ? 2 : 0)) {
            endGame("F4");
        }
    }
}

// ---------------------------------------------------------------- endings

void Session::finishRescue() {
    bool guided = hanaCanGuide() || story_.flags().shuttleGuided;
    summary_.roughLanding = !guided || lightsPlaced() < 3;
    int trust = colony_.trustPercent();
    int alive = colony_.crewAlive();
    std::string code = trust < 50 ? "E3" : alive <= 2 ? "E2" : "E1";
    endGame(code);
}

void Session::endGame(const std::string& code, const std::string& reason) {
    if (ended_) return;
    ended_ = true;
    summary_.code = code;
    summary_.reason = reason;
    summary_.hours = clock_.hour();
    summary_.crewAlive = colony_.crewAlive();
    summary_.systemsBuilt = 0;
    for (const auto& s : colony_.systems())
        if (s->built()) ++summary_.systemsBuilt;
    summary_.trustPercent = colony_.trustPercent();
    // the recorder is the proof; Hana's account (or the flight log) backs it up at the inquiry
    summary_.truth = stock_.storyItems().count("Flight recorder") > 0 &&
                     ((hana().alive() && hana().state() != CrewState::Missing) || stock_.storyItems().count("Flight log") > 0);
    summary_.contactHour = story_.contactHour();
    summary_.reportsMet = (story_.flags().report32Met ? 1 : 0) + (story_.flags().report56Met ? 1 : 0);
    emit(EventType::Ending, code);
}
