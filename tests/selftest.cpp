// Logic self-test: runs without a window. Build with build.bat test.
// Checks the rules the SRS asks us to verify (power budget, bars clamped, reachability, task chain, save/load).
#include "logic/PowerException.h"
#include "logic/Session.h"
#include "logic/Stockpile.h"
#include "logic/StoryDirector.h"
#include <cstdio>
#include <string>

static int failures = 0;
#define CHECK(cond, msg)                                     \
    do {                                                     \
        if (cond) {                                          \
            std::printf("  ok    %s\n", msg);                \
        } else {                                             \
            std::printf("  FAIL  %s\n", msg);                \
            ++failures;                                      \
        }                                                    \
    } while (0)

static bool reachable(Session& s, IVec target) {
    std::vector<IVec> goals;
    for (Dir d : {Dir::Up, Dir::Down, Dir::Left, Dir::Right}) {
        IVec v = dirVec(d), n{target.x + v.x, target.y + v.y};
        if (s.canStand(n) && s.world().passEdge(n, target)) goals.push_back(n);
    }
    Pathfinder pf(World::W, World::H);
    return pf.find(s.player().tile(), goals, [&](IVec a, IVec b) { return s.canMove(a, b); }).has_value();
}

#include <filesystem>
int main() {
    // run from the project folder or from build: use the project folder either way
    if (!std::filesystem::exists("tests") && std::filesystem::exists("../tests")) std::filesystem::current_path("..");
    DataStore data;
    data.loadAll("data");

    std::puts("Stockpile (standalone)");
    {
        Player sp(data.balance.geti("carry_slots"), [&data](const std::string& n) { return data.items.isHeavy(n) ? 2 : 1; });
        std::vector<std::string> narrated;
        Narrator narr{
            [&](const std::string& s) { narrated.push_back("sound:" + s); },
            [&](const std::string& s) { narrated.push_back("toast:" + s); },
            [&](const std::string& s, Tone) { narrated.push_back("msg:" + s); },
            [&](const std::string& s, const std::vector<std::string>&) { narrated.push_back("say:" + s); },
        };
        Stockpile stock(data, sp, narr);
        stock.reset();

        CHECK(stock.scrap() == 0 && stock.cables() == 0 && stock.ice() == 0, "reset starts all counters at zero");
        CHECK(!stock.items().empty(), "reset respawns the world item list");

        stock.addScrap(5);
        CHECK(stock.scrap() == 5, "addScrap adds");
        stock.addScrap(-8);
        CHECK(stock.scrap() == -3, "addScrap never clamps (matches today's unclamped behavior)");

        WorldItem scrapItem{"Scrap", {10, 10}, false};
        narrated.clear();
        stock.pickup(scrapItem);
        CHECK(scrapItem.taken && stock.scrap() == -2, "picking up Scrap increments the counter and marks it taken");
        CHECK(narrated.size() == 2 && narrated[1] == "toast:+1 Scrap", "pickup narrates the exact toast text");

        WorldItem thermal{"Thermal layer", {0, 0}, false};
        narrated.clear();
        stock.pickup(thermal);
        CHECK(stock.hasTool("Thermal layer"), "picking up a tool registers it");
        CHECK(narrated[1] == "toast:GOT THERMAL LAYER" && narrated[2] == "msg:No more cold damage in deep zones.",
              "tool pickup narrates its toast and follow-up message");

        WorldItem recorder{"Flight recorder", {0, 0}, false};
        narrated.clear();
        stock.pickup(recorder);
        CHECK(stock.storyItems().count("Flight recorder") > 0, "picking up a story item registers it");
        CHECK(narrated.back() == "say:ins_flight_recorder", "story-item pickup queues its dialogue line");

        // nearest-item lookup must use the player's live tile, not a stale copy
        sp.teleport({5, 5});
        stock.items().push_back({"Cables", {5, 6}, false});
        stock.items().push_back({"Cables", {50, 50}, false});
        auto nearest = stock.itemTile("Cables");
        CHECK(nearest.has_value() && nearest->x == 5 && nearest->y == 6, "itemTile finds the nearest match to the player's current tile");

        sp.teleport({50, 51});
        auto nearestAfterMove = stock.itemTile("Cables");
        CHECK(nearestAfterMove.has_value() && nearestAfterMove->x == 50 && nearestAfterMove->y == 50,
              "itemTile re-targets after the player moves, proving it reads Player& live, not a stale copy");
    }

    std::puts("StoryDirector (standalone)");
    {
        World w;
        w.generate();
        Colony c(data.balance);
        GameClock gc;
        Pathfinder pf(World::W, World::H);
        Player p(data.balance.geti("carry_slots"), [&data](const std::string& n) { return data.items.isHeavy(n) ? 2 : 1; });
        Narrator stockNarr{[](const std::string&) {}, [](const std::string&) {}, [](const std::string&, Tone) {}, [](const std::string&, const std::vector<std::string>&) {}};
        Stockpile stock(data, p, stockNarr);
        stock.reset();
        DialogueQueue dq(data.dialogue);

        auto noopCallbacks = [] {
            return StoryDirector::Callbacks{
                Narrator{[](const std::string&) {}, [](const std::string&) {}, [](const std::string&, Tone) {}, [](const std::string&, const std::vector<std::string>&) {}},
                [](EventType, const std::string&, Tone, int, const std::string&) {},
                [] {}, [](int, bool) {}, [](float, const std::string&) {},
                [](IVec, IVec) { return true; }, [](int) {}, [] { return false; }};
        };

        // --- reset() ---
        {
            StoryDirector story(c, w, p, gc, pf, stock, dq, data.balance, noopCallbacks());
            story.reset();
            CHECK(story.braces().size() == w.bracePoints().size() && !story.braces()[0], "reset sizes and clears braces");
            CHECK(story.contactHour() == 0 && !story.flags().contact, "reset clears contactHour and flags");
        }

        // --- sealLeak's dialogue_.sayOnce fires once, not twice ---
        {
            dq.clear();
            StoryDirector story(c, w, p, gc, pf, stock, dq, data.balance, noopCallbacks());
            story.reset();
            story.sealLeak(true);   // colony_.crew()[1] (Arjun) is idle by default after Colony::reset()
            bool firstHadLine = !dq.empty();
            if (!dq.empty()) dq.pop();
            story.sealLeak(true);   // call again: a real sayOnce must not re-queue "hint_arjun"
            CHECK(firstHadLine && dq.empty(), "sealLeak's hint_arjun fires via sayOnce, not say (no second line on repeat)");
        }

        // --- stormHits: reactor-on branch never calls recomputeUnits or touches main power ---
        {
            bool recomputed = false;
            auto cb = noopCallbacks();
            cb.recomputeUnits = [&] { recomputed = true; };
            StoryDirector story(c, w, p, gc, pf, stock, dq, data.balance, cb);
            story.reset();
            story.flags().reactorOn = true;
            story.stormHits();
            CHECK(!recomputed && !c.mainPowerOut(), "stormHits: reactor already on skips the power-out branch");
        }

        // --- stormHits: no reactor, battery low -> mainPowerOut true, recomputeUnits called ---
        {
            bool recomputed = false;
            auto cb = noopCallbacks();
            cb.recomputeUnits = [&] { recomputed = true; };
            StoryDirector story(c, w, p, gc, pf, stock, dq, data.balance, cb);
            story.reset();   // flags().reactorOn is false, battery starts at 0 (below battery_safe_level)
            story.stormHits();
            CHECK(recomputed && c.mainPowerOut(), "stormHits: no reactor and low battery cuts main power");
        }

        // --- restartReactor("kiran") stops before flipping reactorOn if hurtKiran ends the run ---
        // `ended` only goes true once hurtKiran actually ran, so a wrongly-reordered check (ended()
        // tested before hurtKiran is called) would leave reactorOn true and hurt false -- catching the
        // exact regression this guards, not just the already-true case.
        {
            bool hurt = false, dead = false;
            auto cb = noopCallbacks();
            cb.hurtKiran = [&](float, const std::string&) { hurt = true; dead = true; };
            cb.ended = [&] { return dead; };
            StoryDirector story(c, w, p, gc, pf, stock, dq, data.balance, cb);
            story.reset();
            story.restartReactor("kiran");
            CHECK(hurt && !story.flags().reactorOn, "restartReactor calls hurtKiran, then stops before setting reactorOn once ended() goes true");
        }

        // --- waitForWindow() stops ticking as soon as the injected `ended` callback goes true ---
        {
            int tickCount = 0;
            gc.reset(0.0f, true);   // hour 0, running; GameClock::WINDOWS[0] == 8, so skipTo(8.02) would tick hours 1..8
            p.teleport({50, 30});   // a base-interior tile: keeps waitForWindow's outside()-suit-cost branch out of play
            auto cb = noopCallbacks();
            cb.tickHour = [&](int) { ++tickCount; };
            cb.ended = [&] { return tickCount >= 3; };
            StoryDirector story(c, w, p, gc, pf, stock, dq, data.balance, cb);
            story.waitForWindow();
            CHECK(tickCount == 3, "waitForWindow stops at the tick where ended() first goes true, not all 8 hours to the window");
        }
    }

    Session s(data);

    std::puts("Resource (operator overloading, clamping)");
    Resource r("Test", 90);
    r += 50;
    CHECK(r.value() == 100.0f, "+= clamps to 100");
    r -= 250;
    CHECK(r.value() == 0.0f, "-= clamps to 0");

    std::puts("Inventory<T> template");
    Inventory<std::string> inv(4, [&](const std::string& n) { return data.items.isHeavy(n) ? 2 : 1; });
    CHECK(inv.add("Power cell") && inv.add("Antenna dish"), "two heavy parts fit in 4 slots");
    CHECK(!inv.add("Sealant"), "a fifth slot is refused");

    std::puts("Power budget and exceptions");
    Colony& c = s.colony();
    bool threw = false;
    try { c.switchOn("oxygen"); } catch (const PowerException& e) { threw = e.reason() == PowerException::Reason::NoPower; }
    CHECK(threw, "switching on before the core is repaired throws NoPower");
    c.setPowered(true);
    c.setPowerUnits(2);
    c.switchOn("oxygen");
    c.switchOn("medical");
    threw = false;
    try { c.switchOn("heater"); } catch (const PowerException& e) { threw = e.reason() == PowerException::Reason::NoFreeUnit; }
    CHECK(threw, "a third system with 2 units throws NoFreeUnit");
    CHECK(c.usedUnits() <= c.powerUnits(), "power in use never exceeds units");
    threw = false;
    try { c.switchOn("comms"); } catch (const PowerException& e) { threw = e.reason() == PowerException::Reason::NotBuilt; }
    CHECK(threw, "comms is refused until the transmitter is built");

    std::puts("Hourly drain (polymorphic systems)");
    float o2 = c.bar(Bar::Oxygen).value();
    c.tickHour();
    CHECK(c.bar(Bar::Oxygen).value() == o2 - 8 + 6, "oxygen: -8 with the leak, +6 from the oxygen system");
    for (int i = 0; i < 80; ++i) c.tickHour();
    bool inRange = true;
    for (Bar b : {Bar::Oxygen, Bar::Warmth, Bar::Water, Bar::Food}) inRange = inRange && c.bar(b).value() >= 0 && c.bar(b).value() <= 100;
    CHECK(inRange, "bars stay within 0..100 after 80 hours");

    std::puts("World reachability from the start tile");
    s.newRun();
    struct T { const char* name; IVec at; } targets[] = {
        {"Power Core", {44, 34}}, {"Comms console", {43, 29}}, {"Medical cabinet", {58, 27}}, {"Oxygen leak", World::LEAK},
        {"Storage shelf", {55, 37}}, {"Hana", World::HANA_TRAP}, {"Antenna site", World::ANTENNA}, {"Wreck generator", World::GENERATOR}};
    for (const T& t : targets) CHECK(reachable(s, t.at), t.name);
    for (const WorldItem& it : s.items())
        if (it.name != "Generator coil") CHECK(reachable(s, it.tile), ("item: " + it.name).c_str());   // the coil sits behind the reactor hatch

    std::puts("Save and load");
    SaveManager saves("tests");
    SaveData snap = s.snapshot();
    CHECK(saves.writeSave(snap), "save.txt written");
    SaveData back;
    CHECK(saves.readSave(back), "save.txt read back");
    s.loadFrom(back);
    CHECK(s.clock().hour() == 0.0f && s.colony().bar(Bar::Oxygen).value() == 60.0f, "state restored");
    saves.deleteSave();

    std::puts("Save and load: Stockpile round-trip (non-trivial state, not just zeros)");
    {
        Session r2(data);
        r2.debugRestorePower();
        r2.debugOpenGate();
        auto use2 = [&](IVec t) { if (auto a = r2.actionAt(t)) if (a->run) a->run(); };
        use2({66, 44});   // Scrap
        use2({70, 58});   // Scrap
        use2({64, 55});   // Scrap (3 total: placing a brace below costs 2, leaving a surplus to check)
        use2({72, 62});   // Cables
        use2({22, 52});   // Cables (2 total: placing a light below costs 1, leaving a surplus to check)
        use2({22, 48});   // Ice
        use2({55, 37});   // Storage shelf: first use grants the Cutter tool
        use2({80, 56});   // Thermal layer
        use2({5, 59});    // Flight recorder (story item)
        use2(r2.world().bracePoints()[0]);     // StoryDirector-owned: a brace placed
        use2(r2.world().lightMounts()[0]);     // StoryDirector-owned: a landing light lit
        use2(r2.world().reactorHatch()[0]);    // StoryDirector-owned: hatchCut flag set (needs the Cutter, already taken above)
        use2(r2.world().padDebris()[0]);       // StoryDirector-owned: a pad debris pile cleared (gate opened above so the action is available)
        r2.debugSetGrace(true);                // the 2h grace window before an unrescued Hour-72 becomes F4
        SaveData snap2 = r2.snapshot();

        Session r3(data);
        r3.loadFrom(snap2);
        CHECK(r3.scrap() == r2.scrap() && r3.scrap() > 0, "scrap round-trips through save/load");
        CHECK(r3.cables() == r2.cables() && r3.cables() > 0, "cables round-trip through save/load");
        CHECK(r3.ice() == r2.ice() && r3.ice() > 0, "ice round-trips through save/load");
        CHECK(r3.hasTool("Cutter") && r3.hasTool("Thermal layer"), "tools round-trip through save/load");
        CHECK(r3.storyItems().count("Flight recorder") > 0, "story items round-trip through save/load");
        CHECK(r3.items().size() == r2.items().size(), "world item list round-trips (same size)");
        int takenBefore = 0, takenAfter = 0;
        for (const auto& it : r2.items()) if (it.taken) ++takenBefore;
        for (const auto& it : r3.items()) if (it.taken) ++takenAfter;
        CHECK(takenBefore == takenAfter && takenBefore > 0, "taken-item flags round-trip through save/load");
        CHECK(r3.braces()[0] == r2.braces()[0] && r3.braces()[0], "StoryDirector: a placed brace round-trips through save/load");
        CHECK(r3.lights()[0] == r2.lights()[0] && r3.lights()[0], "StoryDirector: a lit landing light round-trips through save/load");
        CHECK(r3.flags().hatchCut == r2.flags().hatchCut && r3.flags().hatchCut, "StoryDirector: a StoryFlags bit (hatchCut) round-trips through save/load");
        CHECK(r3.padCleared()[0] == r2.padCleared()[0] && r3.padCleared()[0], "StoryDirector: a cleared pad debris pile round-trips through save/load");
        CHECK(r3.flags().grace == r2.flags().grace && r3.flags().grace, "StoryDirector: the grace flag round-trips through save/load (a reload during the Hour-72 grace window must not fall through to F4)");
    }

    std::puts("Quest chain, played through the real rules");
    s.newRun();
    CHECK(s.quests().currentIndex() == 0, "first goal is the power cell");
    auto use = [&](IVec t) { if (auto a = s.actionAt(t)) { if (a->run) a->run(); return true; } return false; };
    auto walkTo = [&](IVec t) {
        s.clickTile(t);
        for (int i = 0; i < 2000 && s.player().tile() != t; ++i) s.update(0.05f, std::nullopt, false, false, false, 1.0f);
        return s.player().tile() == t;
    };
    auto drain = [&] { while (!s.dialogue().empty()) s.dialogue().pop(); };
    use({55, 39});
    CHECK(s.has("Power cell"), "picked up the power cell");
    use({44, 34});
    CHECK(s.colony().powered() && s.colony().powerUnits() == 2 && s.clock().running(), "Power Core repaired: 2 units, clock running");
    s.toggleSystem("oxygen");
    // the goal here (sealant in a cabinet) sits on a non-standable tile: regression check for the
    // breadcrumb trail, which must route to a reachable neighbor instead of pathfinding onto it directly.
    CHECK(s.goalTarget().has_value(), "breadcrumb: a goal target exists mid-run");
    CHECK(!s.goalPath().empty(), "breadcrumb: a route exists to a non-standable goal tile (cabinet/item/NPC)");
    CHECK(s.goalPath().back() == *s.goalTarget(), "breadcrumb: the path ends exactly on the goal tile");
    use({58, 27});
    use(World::LEAK);
    CHECK(s.colony().leakSealed(), "oxygen leak sealed");
    use({55, 37});
    CHECK(s.hasTool("Cutter"), "took the cutter");
    use(World::HANA_TRAP);
    CHECK(s.hana().state() == CrewState::Following, "Hana cut free and following");
    drain();
    s.debugTeleport({79, 64});
    CHECK(walkTo({57, 30}), "walked Hana back to the Medical Bay");
    CHECK(s.hana().state() == CrewState::Injured, "Hana is on the medical bed");
    drain();
    for (IVec t : {IVec{78, 51}, IVec{82, 55}}) use(t);
    CHECK(s.has("Trauma kit") && s.has("Antenna dish"), "trauma kit and antenna dish picked up");
    s.toggleSystem("medical");
    for (auto& o : s.talkOptions(2))
        if (o.label == "Give trauma kit") o.run();
    CHECK(s.colony().kitGiven(), "kit given to Elena");
    s.debugTeleport({52, 44});
    CHECK(walkTo({50, 30}), "walked back inside: parts stored in cargo");
    for (IVec t : {IVec{12, 43}, IVec{7, 61}, IVec{66, 44}, IVec{70, 58}}) use(t);
    s.debugTeleport({52, 44});
    walkTo({50, 31});
    CHECK(s.transmitterReadyToBuild(), "all transmitter parts collected");
    drain();
    use({43, 29});
    CHECK(s.colony().system("comms")->built(), "transmitter built");
    s.colony().switchOff("oxygen");   // brief trade-off: medical stays on for Hana, comms takes oxygen's unit
    s.toggleSystem("comms");
    CHECK(s.colony().isOn("comms"), "comms powered");
    for (int i = 0; i < 6 && s.colony().transmitter() < 100; ++i) { s.update(1.0f, std::nullopt, false, false, false, 60.0f); drain(); }
    CHECK(s.colony().transmitter() >= 100, "transmitter charged");
    use({43, 29});
    s.toggleSystem("oxygen");
    use(World::ANTENNA);
    CHECK(s.flags().antenna, "antenna set up on the summit");
    if (!s.clock().openWindow()) use(World::ANTENNA);   // wait for the next window
    CHECK(s.clock().openWindow() != 0, "a signal window is open");
    use(World::ANTENNA);
    drain();
    CHECK(s.flags().contact && !s.ended(), "HALCYON contacted, the run goes on");
    {
        // contactHour_ sets reportTarget() away from its 60-fallback; round-trip it through save/load
        // to catch a save/load gap that would silently leave a fresh Session on the fallback value.
        int targetBefore = s.reportTarget();
        SaveData contactSnap = s.snapshot();
        Session r4(data);
        r4.loadFrom(contactSnap);
        CHECK(targetBefore != 60 && r4.reportTarget() == targetBefore, "StoryDirector: contactHour_ (via reportTarget()) round-trips through save/load, not the 60-fallback");
    }

    std::puts("Acts 3 and 4, delegating to the crew");
    auto delegate = [&](int crew, const std::string& word) {
        for (auto& o : s.talkOptions(crew))
            if (o.label.find(word) != std::string::npos) { o.run(); return true; }
        return false;
    };
    auto skip = [&](float hour) { s.debugSkipTo(hour); drain(); };
    for (const WorldItem& it : std::vector<WorldItem>(s.items()))
        if (!it.taken && (it.name == "Scrap" || it.name == "Cables" || it.name == "Ice")) use(it.tile);
    CHECK(s.ice() >= 3 && s.scrap() >= 13 && s.cables() >= 10, "ice, scrap and cables gathered");
    CHECK(delegate(1, "purifier"), "Arjun takes the purifier job");
    use({76, 50});
    use({84, 56});
    CHECK(delegate(2, "greenhouse"), "Elena takes the greenhouse job");
    skip(s.clock().hour() + 2.5f);
    CHECK(s.colony().system("purifier")->built() && s.colony().system("greenhouse")->built(), "purifier and greenhouse built by the crew");
    use({92, 58});
    CHECK(s.flags().hatchCut, "reactor hatch cut open");
    use({93, 61});
    use({44, 34});
    CHECK(s.flags().coilInstalled && s.colony().powerUnits() == 4, "generator coil installed: 4 units");
    s.colony().switchOff("comms");
    s.colony().switchOff("medical");
    s.toggleSystem("purifier");
    s.toggleSystem("greenhouse");
    s.toggleSystem("heater");
    CHECK(s.colony().usedUnits() == 4, "oxygen, purifier, greenhouse and heater running");
    skip(25);
    CHECK(s.clock().act() == 3 && s.flags().act3, "Act 3 started");
    CHECK(delegate(1, "Brace"), "Arjun braces the base");
    skip(s.clock().hour() + 2.2f);
    CHECK(delegate(1, "Brace"), "Arjun braces it again");
    CHECK(delegate(2, "Cover"), "Elena covers the greenhouse");
    if (s.hana().state() == CrewState::Idle) delegate(3, "Plot");
    skip(s.clock().hour() + 4.2f);
    CHECK(s.braces()[0] && s.braces()[1] && s.flags().greenhouseCovered, "storm prep done by the crew");
    skip(45);
    CHECK(s.flags().stormWarned, "storm warning received");
    CHECK(delegate(1, "reactor"), "Arjun restarts the reactor before the storm");
    skip(47.5f);
    CHECK(s.flags().reactorOn && s.colony().crewById("arjun")->alive(), "reactor online, medical stock saved Arjun");
    skip(53);
    CHECK(s.flags().stormPassed && !s.colony().mainPowerOut() && s.colony().damaged().empty(), "storm passed with no damage");
    skip(60.5f);
    CHECK(s.clock().act() == 4 && s.world().gateOpen(), "Act 4: the landing zone gate is open");
    use({91, 52});
    use(World::BEACON_SITE);
    s.puzzleFinished(true);
    CHECK(s.colony().system("beacon")->built(), "beacon built (wire, then sequence)");
    for (IVec t : s.world().padDebris()) use(t);
    for (IVec t : s.world().lightMounts()) use(t);
    CHECK(s.lightsPlaced() == 6, "six landing lights placed");
    { SessionEvent e; while (s.pollEvent(e)) {} }
    s.colony().switchOff("greenhouse");
    s.toggleSystem("beacon");
    CHECK(s.colony().isOn("beacon"), "beacon powered");
    for (IVec t : {World::REACTOR, World::BEACON_SITE, s.world().padDebris()[0], s.world().lightMounts()[0]})
        CHECK(reachable(s, t) || !s.world().solidName(t.x, t.y).empty(), "late-game spot is reachable");
    skip(72.2f);
    CHECK(s.ended(), "the shuttle lands at Hour 72");
    std::printf("        ending %s, crew alive %d, trust %d%%, truth %s, rough landing %s\n", s.summary().code.c_str(), s.summary().crewAlive,
                s.summary().trustPercent, s.summary().truth ? "yes" : "no", s.summary().roughLanding ? "yes" : "no");
    CHECK(s.summary().code == "E1", "ending E1: We Held Together");

    std::puts("Reactor restart: confirm step before the puzzle");
    {
        Session r(data);
        r.debugRestorePower();
        r.colony().setMainPowerOut(true);
        auto a = r.actionAt(World::REACTOR);
        CHECK(a.has_value() && a->label.find("Restart the reactor") != std::string::npos, "Kiran's reactor prompt names the action");
        CHECK(a->puzzle == PuzzleKind::None, "interacting opens a confirm instead of jumping straight into the puzzle");
        if (a->run) a->run();
        { SessionEvent e; bool sawConfirm = false; while (r.pollEvent(e)) sawConfirm |= e.type == EventType::OpenReactorConfirm; CHECK(sawConfirm, "the confirm-open event fires"); }
        CHECK(r.pendingPuzzle() == PuzzleKind::None, "no puzzle starts before the player answers the confirm");
        auto options = r.reactorConfirmOptions();
        CHECK(options.size() == 2, "the confirm offers go-in and not-yet");
        for (auto& o : options)
            if (o.label.find("Not yet") != std::string::npos) o.run();   // decline first: must change nothing
        CHECK(r.pendingPuzzle() == PuzzleKind::None && !r.flags().reactorOn, "declining leaves the reactor untouched");
        for (auto& o : options)
            if (o.label.find("Restart") != std::string::npos) o.run();   // then accept
        CHECK(r.pendingPuzzle() == PuzzleKind::Sequence, "accepting starts the real repair puzzle");
        r.puzzleFinished(true);
        CHECK(r.flags().reactorOn && !r.colony().mainPowerOut(), "solving it brings main power back");
    }

    std::puts("Failure endings");
    s.newRun();
    s.debugRestorePower();
    s.toggleSystem("oxygen");
    s.toggleSystem("heater");
    s.debugSkipTo(26.5f);
    CHECK(s.ended() && s.summary().code == "F1", "no contact by Hour 24: F1 Signal Lost");
    std::printf("\n%s: %d failure(s)\n", failures ? "FAILED" : "PASSED", failures);
    return failures ? 1 : 0;
}
