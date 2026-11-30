# StoryDirector Extraction Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Extract the story-progress state and story-action behavior currently spread across `Session` (StoryFlags, contactHour_, braced_/lit_/padCleared_, and 22 methods in SessionStory.cpp) into a standalone `StoryDirector` class — the second slice of the `Session` god-object split, following the `Stockpile` extraction (commits 7f249ce, 2f100b7, 03bb076).

**Architecture:** `StoryDirector` owns `StoryFlags`, `contactHour_`, and the `braced_`/`lit_`/`padCleared_` progress vectors, plus the 22 methods that read/write them (`checkActs`, `statusReport`, `stormHits`, `stormEnds`, and 18 story-action verbs). It holds direct references to the collaborators it genuinely needs (`Colony&`, `World&`, `Player&`, `GameClock&`, `Pathfinder&`, `Stockpile&`, `DialogueQueue&`, `const Balance&`), plus a `Callbacks` bundle (reusing `Stockpile.h`'s `Narrator` for sound/toast/message/say, plus `emit`/`recomputeUnits`/`addTrust`/`hurtKiran`/`canMove`/`tickHour`/`ended` — things that still belong to `Session` or a future slice). `Session` keeps `tickHour()` itself, `endGame()`, `finishRescue()`, and `ended_`/`summary_` (run-lifecycle state read by nearly every file) — these do not move. `Session`'s public API (`flags()`, `braces()`, `lights()`, `padCleared()`, `lightsPlaced()`, `stormWarningHour()`, `reportTarget()`) keeps its exact current signatures, forwarding to `story_`.

**Tech Stack:** C++17, no new dependencies.

**Spec:** This document's Goal/Architecture sections (brainstormed and approved in-conversation; no separate design-doc file, following the same precedent as the Stockpile plan).

## Global Constraints

- Every save-file field name (`"contact_hour"`, `"braced"`, `"lit"`, `"pad"`, `"flags"`) stays byte-identical.
- `Session`'s public methods (`flags()`, `braces()`, `lights()`, `padCleared()`, `lightsPlaced()`, `stormWarningHour()`, `reportTarget()`) keep their exact current signatures — nothing outside `Session`'s own six `.cpp` files changes.
- `tickHour()`, `endGame()`, `finishRescue()`, `ended_`, `summary_`, `hurtKiran()` stay in `Session` — explicitly out of scope for this slice.
- Full rebuild clean (`build.bat test`), full self-test suite green, and the 12-scenario playtest bot reaches the identical baseline endings (`E1 x5 E3 x1 F1 x3 F2 x1 F3 x1 F4 x1`).

## Review Focus

- **`waitForWindow()`'s re-entrant call into `tickHour()`.** It calls `tickHour(h)` in a loop while skipping to the next signal window, and that loop must stop if the run ends mid-skip (`if (ended_) return`). Once `tickHour` and `ended_` become injected callbacks, it's easy to get the early-return check silently dropped or reordered. Checked: the existing selftest suite never actually calls `waitForWindow()` at all (it uses `debugSkipTo()`, a different code path, exclusively) — there is no existing coverage here to rely on, unlike what a first pass at this list might assume. Task 1 adds a dedicated standalone test: inject a `tickHour` callback that counts its calls and flips `ended` true after the 3rd, start `waitForWindow()` from a clock position several hours before the next window, and assert it stops at exactly 3 calls, not the full distance to the window.
- **`sealLeak`/`buildTransmitter`'s direct `dialogue_.sayOnce(...)` calls**, distinct from the `say()` callback (`sayOnce` only shows a line once ever; `say()` always queues it). Easy to collapse into the wrong one when moving. Task 1's test asserts the hint lines fire through `sayOnce` semantics specifically (second call produces no new dialogue).
- **`stormHits()`'s branch into `colony_.setMainPowerOut(true); recomputeUnits();`** — the only place in the moved methods where a callback (`recomputeUnits`) and owned state (nothing here, but it's adjacent to `flags_.reactorOn`) interact in the same branch. Task 1's test exercises both the "reactor already on" and "no reactor, power goes dark" branches to make sure the right one fires.
- **`restartReactor("kiran")`'s early return when `hurtKiran` ends the game** (`if (ended_) return;` before setting `flags_.reactorOn = true`). Once `hurtKiran` and `ended()` are both callbacks, it's easy to lose the ordering (must check `ended()` *after* calling `hurtKiran`, before mutating `flags_`). Task 1's test asserts that when the injected `hurtKiran` callback simulates ending the run, `flags_.reactorOn` stays false.
- **Save/load round-trip for the newly-moved fields** (`contactHour_`, `braced_`, `lit_`, `padCleared_`, `flags_`) losing a field the same way the Stockpile extraction's `splitList` bug did. The existing "Save and load: Stockpile round-trip" selftest pattern is extended in Task 2 to also set and round-trip a few `StoryDirector`-owned fields (a brace placed, a light lit, pad debris cleared, `contactHour_` non-zero, a couple of `StoryFlags` bits set).

---

## File Structure

- **Create:** `src/logic/StoryDirector.h` — the `StoryFlags` struct (moved here, verbatim, from `Session.h`), the `StoryDirector` class, and its `Callbacks` struct (reusing `Narrator` from `Stockpile.h`).
- **Create:** `src/logic/StoryDirector.cpp` — its implementation (bodies moved verbatim from `SessionStory.cpp`, Session.cpp's `checkActs`, and the three progress-vector lines in `resetCore()`).
- **Modify:** `src/logic/Session.h` — remove the 22 method declarations, remove the `StoryFlags` struct definition entirely (it moves to `StoryDirector.h` — same circular-include reason `WorldItem`/`Tone` moved during the Stockpile extraction: `StoryDirector.h` needs `StoryFlags` for its `flags()` method, but `Session.h` would otherwise only define `StoryFlags` *after* the point where it includes `StoryDirector.h`), remove `braced_`/`lit_`/`padCleared_`/`contactHour_` fields, add `#include "logic/StoryDirector.h"` and a `StoryDirector story_` member declared right after `stock_`. The two other files that reference the `StoryFlags` type name (`src/logic/Session.cpp`'s old `resetCore()`, deleted along with that block, and `src/render/WorldRenderer.cpp:361`'s `const StoryFlags& fl = s.flags();`) both already reach it through their existing `#include "logic/Session.h"`, so moving the definition needs no new includes at either site.
- **Modify:** `src/logic/Session.cpp`, `SessionCrew.cpp`, `SessionInteract.cpp`, `SessionQuests.cpp`, `SessionSave.cpp`, `SessionStory.cpp` — replace direct field/method access with `story_.` calls; delete the 22 moved method bodies from `SessionStory.cpp` (it will end up containing only `tickHour()`, `endGame()`, `finishRescue()` once this plan is done — small enough that renaming the file is not part of this plan; leave it named `SessionStory.cpp`).
- **Test:** `tests/selftest.cpp` — new standalone `StoryDirector` section (Task 1), existing suite re-verified unchanged plus extended for the Review Focus save/load case (Task 2).

---

### Task 1: Create `StoryDirector` and prove it standalone

**Files:**
- Create: `src/logic/StoryDirector.h`
- Create: `src/logic/StoryDirector.cpp`
- Modify: `tests/selftest.cpp` (new test section only)

**Interfaces:**
- Produces (used by Task 2):
  ```cpp
  struct StoryFlags {   // moved verbatim from Session.h, same 25 bools in the same order (save-format bit order)
      bool oxygenOnce = false, sealantTaken = false, transmitterTaken = false, antenna = false, contact = false;
      bool generator = false, suitWarned = false, healthWarned = false;
      bool act3 = false, act4 = false;
      bool podLanded = false, podOpened = false;
      bool purifierOnce = false, hatchCut = false, coilInstalled = false;
      bool greenhouseCovered = false, firstMeal = false, reactorOn = false;
      bool stormWarned = false, stormPassed = false;
      bool report32 = false, report32Met = false, report56 = false, report56Met = false;
      bool shuttleGuided = false, hanaPlotted = false, grace = false;
      bool waterReserve = false;
  };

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
                    Stockpile& stock, DialogueQueue& dialogue, const Balance& balance, Callbacks cb);

      void reset();   // flags_ = StoryFlags{}; contactHour_ = 0; braced_/lit_/padCleared_ resized to
                       // world_.bracePoints()/lightMounts()/padDebris() sizes, all false

      StoryFlags& flags(); const StoryFlags& flags() const;
      int contactHour() const; void setContactHour(int h);
      std::vector<bool>& braces(); const std::vector<bool>& braces() const;
      std::vector<bool>& lights(); const std::vector<bool>& lights() const;
      std::vector<bool>& padCleared(); const std::vector<bool>& padCleared() const;
      int lightsPlaced() const;        // count(lights(), true)
      int stormWarningHour() const;    // flags().report32 && !flags().report32Met ? 47 : 44
      int reportTarget() const;        // contactHour()==8?40:16?50:60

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
  };
  ```
- All 22 method bodies are moved verbatim from `SessionStory.cpp`'s current implementations and `Session::checkActs()` in `Session.cpp` — read them before moving; their exact current bodies are the spec for this step, with these substitutions: `sound(x)` → `cb_.narrate.sound(x)`, `toast(x)` → `cb_.narrate.toast(x)`, `message(x,t)` → `cb_.narrate.message(x,t)`, `say(x,...)` → `cb_.narrate.say(x)` (note: `say()`'s current signature takes an optional `args` vector for dialogue substitution; `Narrator::say` takes only a `const std::string&` — check each call site moved: every `say(...)` call in the 22 methods passes either zero or one string arg already formatted inline (e.g. `say("voss_" + std::to_string(w))`), never the `{arg1, arg2}` vector form used elsewhere in the codebase, so this is a safe signature match; if Task 1's verbatim-move step finds one that doesn't fit, that's a plan gap — rule on it and widen `Narrator::say` to accept the vector form, ledgered), `emit(EventType::X, ...)` → `cb_.emit(EventType::X, ...)` with every argument explicit (no relying on `Session::emit`'s defaults), `recomputeUnits()` → `cb_.recomputeUnits()`, `addTrust(w, b)` → `cb_.addTrust(w, b)`, `hurtKiran(a, w)` → `cb_.hurtKiran(a, w)`, `canMove(a,b)` lambda in `waitForWindow`'s pathfinder call → `cb_.canMove(a, b)`, `tickHour(h)` in `waitForWindow`'s loop → `cb_.tickHour(h)`, `ended_` reads → `cb_.ended()`, `dialogue_.sayOnce(...)` → unchanged (direct call, `dialogue_` is a held reference), `bal_.get(...)`/`bal_.geti(...)` → unchanged (direct call, `bal_` is a held reference), `outside()` → a small private `bool outside() const { return world_.roomAt(player_.tile().x, player_.tile().y) == "out"; }` helper (same logic `Session::outside()` uses).
- `joinList`/`fmt0` (used in `stormHits`/`statusReport`) come from `#include "logic/SessionShared.h"` + `using namespace session_detail;`, same as every other `Session*.cpp` file.

- [ ] **Step 1: Write the failing test section in `tests/selftest.cpp`**

Add a new `std::puts("StoryDirector (standalone)")` section, independent of the `Session s(data)` used by the rest of the file. Construct collaborators the same way `Session`'s own constructor does: `World w; w.generate(); Colony c(data.balance); GameClock gc; Pathfinder pf(World::W, World::H); Player p(data.balance.geti("carry_slots"), [&data](const std::string& n) { return data.items.isHeavy(n) ? 2 : 1; }); Stockpile stock(data, p, Narrator{...no-op lambdas...}); stock.reset(); DialogueQueue dq(data.dialogue);`. A fresh `StoryDirector` is built per sub-test below (its `Callbacks` differ per case), each wrapped in its own `{ }` block so locals don't leak between cases:

```cpp
// --- reset() ---
{
    bool recomputed = false;
    StoryDirector story(c, w, p, gc, pf, stock, dq, data.balance,
                        StoryDirector::Callbacks{Narrator{[](auto&){}, [](auto&){}, [](auto&, Tone){}, [](auto&){}},
                        [](EventType, const std::string&, Tone, int, const std::string&) {}, [&] { recomputed = true; },
                        [](int, bool) {}, [](float, const std::string&) {}, [](IVec, IVec) { return true; },
                        [](int) {}, [] { return false; }});
    story.reset();
    CHECK(story.braces().size() == w.bracePoints().size() && !story.braces()[0], "reset sizes and clears braces");
    CHECK(story.contactHour() == 0 && !story.flags().contact, "reset clears contactHour and flags");
}

// --- sealLeak's dialogue_.sayOnce fires once, not twice ---
{
    dq.clear();
    StoryDirector story(c, w, p, gc, pf, stock, dq, data.balance, /* same no-op Callbacks as above */);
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
    StoryDirector story(c, w, p, gc, pf, stock, dq, data.balance,
                        StoryDirector::Callbacks{/* narrate no-ops */ Narrator{...}, /* emit */ [](...) {},
                        [&] { recomputed = true; }, [](int, bool) {}, [](float, const std::string&) {},
                        [](IVec, IVec) { return true; }, [](int) {}, [] { return false; }});
    story.reset();
    story.flags().reactorOn = true;
    story.stormHits();
    CHECK(!recomputed && !c.mainPowerOut(), "stormHits: reactor already on skips the power-out branch");
}

// --- stormHits: no reactor, battery low -> mainPowerOut true, recomputeUnits called ---
{
    bool recomputed = false;
    StoryDirector story(c, w, p, gc, pf, stock, dq, data.balance, /* Callbacks as above, recomputed captured fresh */);
    story.reset();   // flags().reactorOn is false, battery starts at 0 (below battery_safe_level)
    story.stormHits();
    CHECK(recomputed && c.mainPowerOut(), "stormHits: no reactor and low battery cuts main power");
}

// --- restartReactor("kiran") stops before flipping reactorOn if hurtKiran ends the run ---
{
    bool reactorOnAfter;
    StoryDirector story(c, w, p, gc, pf, stock, dq, data.balance,
                        StoryDirector::Callbacks{/* narrate no-ops */, /* emit no-op */,
                        [] {}, [](int, bool) {}, /* hurtKiran */ [](float, const std::string&) {},
                        [](IVec, IVec) { return true; }, [](int) {}, /* ended */ [] { return true; }});
    story.reset();
    story.restartReactor("kiran");
    CHECK(!story.flags().reactorOn, "restartReactor stops before setting reactorOn when hurtKiran ends the run");
}

// --- waitForWindow() stops ticking as soon as the injected `ended` callback goes true ---
{
    int tickCount = 0;
    gc.reset(0.0f, true);   // hour 0, running; GameClock::WINDOWS[0] == 8, so skipTo(8.02) would tick hours 1..8
    p.teleport({50, 30});   // a base-interior tile: keeps waitForWindow's outside()-suit-cost branch out of play
    StoryDirector story(c, w, p, gc, pf, stock, dq, data.balance,
                        StoryDirector::Callbacks{/* narrate no-ops */, /* emit no-op */, [] {}, [](int, bool) {},
                        [](float, const std::string&) {}, [](IVec, IVec) { return true; },
                        /* tickHour */ [&](int) { ++tickCount; },
                        /* ended */ [&] { return tickCount >= 3; }});
    story.waitForWindow();
    CHECK(tickCount == 3, "waitForWindow stops at the tick where ended() first goes true, not all 8 hours to the window");
}
```

(The sketch above elides repeating the identical `Narrator` no-op struct literal each time for brevity — the implementer writes it out, or factors a small local `noopNarrator()`/`noopCallbacks()` helper lambda-returning-function in the test file to avoid repetition across the five sub-tests; either is fine, it's test-only code.)

- [ ] **Step 2: Run the build to verify it fails**

Run: `build.bat test`
Expected: compile error — `StoryDirector` is undefined.

- [ ] **Step 3: Implement `StoryDirector.h`/`StoryDirector.cpp` in `src/logic/`**

Per the Interfaces block above.

- [ ] **Step 4: Run the build and the new test section**

Run: `build.bat test`
Expected: clean build, every `StoryDirector (standalone)` check prints `ok`, full pre-existing suite still green (nothing else was touched).

- [ ] **Step 5: Commit**

```bash
git add src/logic/StoryDirector.h src/logic/StoryDirector.cpp tests/selftest.cpp
git commit -m "Add standalone StoryDirector class (unused by Session yet)"
```

---

### Task 2: Wire `StoryDirector` into `Session`, remove the fields and methods it replaces

**Files:**
- Modify: `src/logic/Session.h`, `Session.cpp`, `SessionCrew.cpp`, `SessionInteract.cpp`, `SessionQuests.cpp`, `SessionSave.cpp`, `SessionStory.cpp`

**Interfaces:**
- Consumes: the `StoryDirector` public API from Task 1, unchanged.
- Produces: `Session`'s existing public methods (`flags()`, `braces()`, `lights()`, `padCleared()`, `lightsPlaced()`, `stormWarningHour()`, `reportTarget()`) keep their exact current signatures.

- [ ] **Step 1: In `Session.h`, add the member and delete what moved**

Add `#include "logic/StoryDirector.h"`. Delete the 22 method declarations now owned by `StoryDirector` (`checkActs` included; `tickHour`, `endGame`, `finishRescue`, `recomputeUnits`, `addTrust`, `hurtKiran` stay). Delete the `StoryFlags` struct definition (moves to `StoryDirector.h`, see File Structure above). Replace the `StoryFlags flags_;` and `std::vector<bool> braced_, lit_, padCleared_;` and `int contactHour_ = 0;` fields with a single `StoryDirector story_;` member declared right after `stock_`. Keep the public `flags()`, `braces()`, `lights()`, `padCleared()`, `lightsPlaced()`, `stormWarningHour()`, `reportTarget()` declarations as-is (bodies change in Step 4).

- [ ] **Step 2: Construct `story_` in `Session`'s constructor, in `Session.cpp`**

`Session::Session(const DataStore& data)`'s member-initializer list gains `story_(colony_, world_, player_, clock_, pathfinder_, stock_, dialogue_, bal_, StoryDirector::Callbacks{...})`, where the `Callbacks` lambdas forward to `this`'s existing private `sound()`/`toast()`/`message()`/`say()`/`emit()`/`recomputeUnits()`/`addTrust()`/`hurtKiran()`/`canMove()`/`tickHour()` and `[this]{ return ended_; }`.

- [ ] **Step 3: Replace direct field/method access with `story_.` calls across the six `Session*.cpp` files**

Mechanical replacements (no logic changes), grouped by file:

- `Session.cpp`: `resetCore()`'s `flags_ = StoryFlags{}; braced_.assign(...); lit_.assign(...); padCleared_.assign(...); ... contactHour_ = 0;` block becomes `story_.reset();`. `lightsPlaced()`'s body becomes a forward to `story_.lightsPlaced()`. `update()`'s bare `checkActs();` becomes `story_.checkActs();`.
- `SessionCrew.cpp`: every `flags_.X` read → `story_.flags().X`; every `braced_` read → `story_.braces()`.
- `SessionInteract.cpp`: every `flags_.X` → `story_.flags().X` (including writes like `flags_.hatchCut = true;` → `story_.flags().hatchCut = true;`); every `braced_[i]`/`lit_[i]`/`padCleared_[i]` read or write → `story_.braces()[i]`/`story_.lights()[i]`/`story_.padCleared()[i]`; every call to a moved method (`restorePower()`, `installCoil()`, `repairNext(...)`, `sealLeak(...)`, `buildTransmitter(...)`, `buildPurifier(...)`, `buildGreenhouse(...)`, `coverGreenhouse(...)`, `placeBrace(...)`, `buildBeacon()`, `openPod()`, `placeAntenna()`, `waitForWindow()`, `contactMade()`) → `story_.<name>(...)`.
- `SessionQuests.cpp`: every `flags_.X` → `story_.flags().X`; every `braced_`/`lit_`/`padCleared_` → `story_.braces()`/`story_.lights()`/`story_.padCleared()`; `reportTarget()`'s body (currently here) moves to `StoryDirector::reportTarget()` — `SessionQuests.cpp` no longer defines it.
- `SessionSave.cpp`: `snapshot()`'s reads of `contactHour_`, `braced_`, `lit_`, `padCleared_`, and the whole `flags_` bit-packing block → the matching `story_.` accessors (field name strings stay identical). `loadFrom()`'s writes (`contactHour_ = ...`, `readBools(..., braced_)`, the `flags_.oxygenOnce = f[0]; ...` block) → `story_.setContactHour(...)`, `readBools(..., story_.braces())`, `story_.flags().oxygenOnce = f[0]; ...` (via the non-const `flags()` accessor).
- `SessionStory.cpp`: delete the 22 moved method bodies entirely (everything except nothing remains to call — this file now only needs to keep `tickHour()`; `endGame()`/`finishRescue()` currently also live here — confirm their exact current location before deciding whether they stay in `SessionStory.cpp` or this plan's executor moves them to `Session.cpp` for file-name accuracy; either is fine, not a functional decision). Every internal call from `tickHour()` to a moved method (`stormHits()`, `stormEnds()`, `statusReport(h)`, `finishRescue()` stays local) → `story_.stormHits()` etc. Every `flags_.X` read inside `tickHour()` → `story_.flags().X`.

- [ ] **Step 4: Update `Session.h`'s public forwarding methods**

`flags()`, `braces()`, `lights()`, `padCleared()`, `lightsPlaced()`, `stormWarningHour()`, `reportTarget()` — each now reads through `story_.` instead of the deleted fields, same public signature as before.

- [ ] **Step 5: Extend the save/load round-trip test for the Review Focus item**

In `tests/selftest.cpp`'s "Save and load: Stockpile round-trip" section (or a new adjacent section), also set a few `StoryDirector`-owned fields to non-default values before snapshotting (e.g. place one brace, light one landing light, clear one pad-debris spot, call something that sets `contactHour_` non-zero such as triggering `contactMade()` via the real quest flow already exercised earlier in the suite, flip a couple of `StoryFlags` bits that aren't already covered by the existing "state restored" check), snapshot, reload into a fresh `Session`, and assert each round-trips.

- [ ] **Step 6: Run the full build and test suite**

Run: `build.bat test`
Expected: clean build, every check (including the new Task 1 and Task 2-added sections) prints `ok`, `PASSED: 0 failure(s)`.

- [ ] **Step 7: Run the playtest bot**

Run: `build\playtest.exe`
Expected: the same 12 endings as the last verified baseline (`E1 x5 E3 x1 F1 x3 F2 x1 F3 x1 F4 x1`).

- [ ] **Step 8: Commit**

```bash
git add src/logic/Session.h src/logic/Session.cpp src/logic/SessionCrew.cpp src/logic/SessionInteract.cpp src/logic/SessionQuests.cpp src/logic/SessionSave.cpp src/logic/SessionStory.cpp tests/selftest.cpp
git commit -m "Wire StoryDirector into Session, remove the fields and methods it replaces"
```

**If this task grows substantially beyond the file list above** (e.g. the verbatim-move in Task 1 Step 3 surfaces a `say()` signature mismatch wide enough to need touching call sites outside the 22 moved methods) — stop, say so, and treat the overrun as a new ledgered ruling rather than silently expanding Task 2's diff; this mirrors how the Stockpile extraction handled its two plan gaps (the `WorldItem`/`Tone` header-circularity fix and the missing `tools()` accessor).
