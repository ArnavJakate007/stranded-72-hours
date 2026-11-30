# Stockpile Extraction Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Extract the inventory/materials bookkeeping currently spread across `Session` (scrap/cables/ice counters, tools, story items, base cargo, world items) into a standalone `Stockpile` class — the first slice of the larger `Session` god-object split.

**Architecture:** `Stockpile` owns the data (`items_`, `cargo_`, `tools_`, `story_`, `scrap_`, `cables_`, `ice_`) and the six behaviors that only touch it (`has`, `takeItem`, `itemTile`, `pickup`, `heavyLoad`, `materialTarget`), plus mutators the moved-out field-arithmetic call sites need (`addScrap`, `addCables`, `addIce`, `addTool`, `addStoryItem`, `addCargo`, `reset`). It holds a `Player&` (carried-items checks) and `const DataStore&` (item-weight lookups) as constructor-injected collaborators, and a small `Narrator` struct of callbacks for the toast/sound/dialogue lines `pickup()` fires, so it never depends on `Session` itself. `Session` keeps its existing public methods (`scrap()`, `cargo()`, `has()`, etc.) with identical signatures, each now a one-line forward to `stock_.xxx()` — so no caller outside `Session`'s own six `.cpp` files changes at all.

**Tech Stack:** C++17, no new dependencies.

**Spec:** This document's Goal/Architecture sections above (brainstormed and approved in-conversation; no separate design-doc file for this small change).

## Global Constraints

- Every save-file field name (`"scrap"`, `"cables"`, `"ice"`, `"tools"`, `"story"`, `"cargo_" + name`, `"items_taken"`) stays byte-identical — this is a structural move, not a save-format change.
- `Stockpile`'s field-arithmetic methods (`addScrap` etc.) must not clamp values that were previously unclamped — matching today's behavior exactly, not adding new validation.
- Full rebuild clean (`build.bat test`), all existing self-test checks pass, and the 12-scenario playtest bot reaches the identical 12 endings it reaches today.
- No file outside `src/logic/Session.h` and the six `src/logic/Session*.cpp` files changes in Task 2 — every other caller goes through `Session`'s unchanged public API.

## Review Focus

- **Narration text changes silently.** `pickup()`'s toast/message strings ("+1 Scrap", "GOT THERMAL LAYER", "Hands full: ... slot(s)...", "Heavy part: you walk slower.") are player-visible copy; a refactor-induced typo would ship invisibly. Task 1 pins the exact strings.
- **Dialogue lines stop firing.** `pickup()`'s `Flight log`/`Flight recorder` case queues a dialogue line (`ins_flight_log`/`ins_flight_recorder`) through `say()`, not just a toast — easy to drop when splitting the narration callback into pieces. Task 1 asserts the dialogue queue actually receives it.
- **Nearest-item lookup breaks once `Stockpile` holds its own `Player&`.** `itemTile()`/`materialTarget()` depend on `player_.tile()` at call time; if `Stockpile` captured a stale position instead of the live reference, distance-based lookups would silently return the wrong item. Task 1 tests two same-named items at different distances.
- **Unclamped counters start getting clamped "for safety."** `scrap_ -= 2` etc. never clamped to 0 before; a reasonable implementer might add `std::max(0, ...)` out of habit. Task 1 explicitly tests over-spending leaves the same (possibly negative) value as today.
- **Save/load round-trip silently drops a field.** With 7 fields moving to a new object, it's easy to forward 6 of 7 accessors and miss one. Task 2's verification step is the existing full self-test suite, which already round-trips every one of these fields through `snapshot()`/`loadFrom()` — no new save/load test needed, just confirm it still passes.

---

## File Structure

- **Create:** `src/logic/Stockpile.h` — the `Stockpile` class, the `Narrator` struct, and the `WorldItem` struct (moved here from `Session.h` to avoid a circular include: `Stockpile` needs `WorldItem`, and `Session.h` will need `Stockpile.h`).
- **Create:** `src/logic/Stockpile.cpp` — its implementation (bodies moved verbatim from `Session.cpp`/`SessionStory.cpp` where they already exist).
- **Modify:** `src/logic/Types.h` — add `enum class Tone { Info, Good, Warn, Bad };` (moved here from `Session.h` for the same circular-include reason: `Stockpile.h`'s `Narrator::message` callback needs `Tone`).
- **Modify:** `src/logic/Session.h` — remove `WorldItem`, `Tone`, the 7 fields, and the 6 method declarations that move; add `#include "logic/Stockpile.h"` and a `Stockpile stock_;` member (declared where `items_`/`cargo_`/etc. are today — i.e. after `player_`, so construction order stays valid since `Stockpile` holds a `Player&`); keep `scrap()`, `cables()`, `ice()`, `hasTool()`, `storyItems()`, `cargo()`, `items()`, `has()` as public methods with unchanged signatures, bodies now forwarding to `stock_`.
- **Modify:** `src/logic/Session.cpp`, `SessionCrew.cpp`, `SessionInteract.cpp`, `SessionQuests.cpp`, `SessionSave.cpp`, `SessionStory.cpp` — replace direct field access with `stock_.` calls; delete the 6 method bodies now owned by `Stockpile`.
- **Test:** `tests/selftest.cpp` — new standalone `Stockpile` section (Task 1), existing suite re-verified unchanged (Task 2).

---

### Task 1: Create `Stockpile` and prove it standalone

**Files:**
- Create: `src/logic/Stockpile.h`
- Create: `src/logic/Stockpile.cpp`
- Modify: `src/logic/Types.h` (add `Tone`)
- Modify: `src/logic/Session.h` (delete the now-duplicate `Tone` definition only — its 7 fields and 6 methods are untouched until Task 2)
- Modify: `tests/selftest.cpp` (new test section, no existing section touched)

**Interfaces:**
- Produces (used by Task 2):
  ```cpp
  struct WorldItem { std::string name; IVec tile; bool taken = false; };

  struct Narrator {
      std::function<void(const std::string&)> sound;
      std::function<void(const std::string&)> toast;
      std::function<void(const std::string&, Tone)> message;
      std::function<void(const std::string&)> say;   // queues a dialogue line by id
  };

  class Stockpile {
  public:
      Stockpile(const DataStore& data, Player& player, Narrator narrate);
      void reset();   // clears scrap/cables/ice/tools/story/cargo, respawns world items from kSpawns

      bool has(const std::string& item) const;
      bool takeItem(const std::string& name);
      std::optional<IVec> itemTile(const std::string& name) const;
      void pickup(WorldItem& it);
      bool heavyLoad() const;
      std::optional<IVec> materialTarget(int scrapNeed, int cableNeed, std::optional<IVec> fallback) const;

      int scrap() const; void addScrap(int delta);
      int cables() const; void addCables(int delta);
      int ice() const; void addIce(int delta);
      bool hasTool(const std::string& t) const; void addTool(const std::string& t);
      const std::set<std::string>& storyItems() const; void addStoryItem(const std::string& s);
      const std::map<std::string, int>& cargo() const; void addCargo(const std::string& name, int n = 1);
      std::vector<WorldItem>& items(); const std::vector<WorldItem>& items() const;
  };
  ```
- `reset()`'s world-item spawn list is the existing `session_detail::kSpawns` array in `logic/SessionShared.h` — reuse it, do not duplicate it. (`SessionShared.h` is already a free header both `Stockpile.cpp` and the `Session*.cpp` files can include.)

- [ ] **Step 1: Write the failing test section in `tests/selftest.cpp`**

Add near the top of `main()`, after the existing `DataStore data; data.loadAll("data");` line, before any other test output — its own `std::puts("Stockpile (standalone)")` section, fully independent of the `Session s(data);` used by the rest of the file:

```cpp
Player sp(data.balance.geti("carry_slots"), [&data](const std::string& n) { return data.items.isHeavy(n) ? 2 : 1; });
std::vector<std::string> narrated;
Narrator narr{
    [&](const std::string& s) { narrated.push_back("sound:" + s); },
    [&](const std::string& s) { narrated.push_back("toast:" + s); },
    [&](const std::string& s, Tone) { narrated.push_back("msg:" + s); },
    [&](const std::string& s) { narrated.push_back("say:" + s); },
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
```

- [ ] **Step 2: Run the build to verify it fails**

Run: `build.bat test`
Expected: compile error — `Stockpile`, `WorldItem`, `Narrator` and `Tone` (if not yet in `Types.h`) are undefined.

- [ ] **Step 3: Add `Tone` to `src/logic/Types.h`**

Add `enum class Tone { Info, Good, Warn, Bad };` to `Types.h`. Do not remove it from `Session.h` yet — that happens in Task 2 (removing it now would be an unrelated edit to a file Task 1 isn't supposed to touch structurally beyond this one addition... but since `Session.h` currently *defines* `Tone` and `Types.h` would now also define it, this step must also delete the `Session.h` definition in this same step to avoid a duplicate-definition error. `Session.h` already `#include "logic/Types.h"`, so no new include is needed there.)

- [ ] **Step 4: Implement `Stockpile.h`/`Stockpile.cpp` in `src/logic/`**

Move `WorldItem`'s definition out of `Session.h` into `Stockpile.h`. Implement the class per the Interfaces block above. Body logic for `has`, `takeItem`, `itemTile`, `pickup`, `heavyLoad`, `materialTarget` is moved verbatim from `Session.cpp`'s/`SessionStory.cpp`'s current implementations (read them before moving — their exact current bodies are the spec for this step). `reset()`'s body is moved from the relevant lines of `Session::resetCore()` in `Session.cpp`. `pickup()` calls `narrate_.sound(...)`, `narrate_.toast(...)`, `narrate_.message(...)`, `narrate_.say(...)` in place of the private `sound()`/`toast()`/`message()`/`say()` calls it used as a `Session` method.

- [ ] **Step 5: Run the build and the new test section**

Run: `build.bat test`
Expected: clean build, every `Stockpile (standalone)` check prints `ok`. `Session` itself does not compile yet if Task 1 already removed anything from `Session.h`/`.cpp` — it should not have; this task only *adds* `Stockpile` and `Tone`, touching `Session.h` solely to delete the now-duplicate `Tone` definition. Confirm the rest of the existing suite still runs and passes (it will, since nothing it depends on changed).

- [ ] **Step 6: Commit**

```bash
git add src/logic/Stockpile.h src/logic/Stockpile.cpp src/logic/Types.h src/logic/Session.h tests/selftest.cpp
git commit -m "Add standalone Stockpile class (unused by Session yet)"
```

---

### Task 2: Wire `Stockpile` into `Session`, remove the old fields

**Files:**
- Modify: `src/logic/Session.h`
- Modify: `src/logic/Session.cpp`
- Modify: `src/logic/SessionCrew.cpp`
- Modify: `src/logic/SessionInteract.cpp`
- Modify: `src/logic/SessionQuests.cpp`
- Modify: `src/logic/SessionSave.cpp`
- Modify: `src/logic/SessionStory.cpp`

**Interfaces:**
- Consumes: the `Stockpile` public API from Task 1, unchanged.
- Produces: `Session`'s existing public methods (`scrap()`, `cables()`, `ice()`, `hasTool()`, `storyItems()`, `cargo()`, `items()`, `has()`) keep their exact current signatures — nothing outside `Session`'s own six `.cpp` files needs to change.

- [ ] **Step 1: In `Session.h`, add the member and delete what moved**

Add `#include "logic/Stockpile.h"`. Delete the `WorldItem` struct (now in `Stockpile.h`) and the `Tone` enum (now in `Types.h`, already removed from here in Task 1). Replace the field block (`items_`, `cargo_`, `tools_`, `story_`, `scrap_`, `cables_`, `ice_`) with a single `Stockpile stock_;` member in that same declaration position (after `player_`). Delete the private declarations of `itemTile()`, `materialTarget()` (now `Stockpile`'s), keep the public `items()`, `cargo()`, `scrap()`, `cables()`, `ice()`, `hasTool()`, `storyItems()`, `has()` declarations as-is (bodies change in Step 2/3). Delete `heavyLoad()`'s and `pickup()`'s declarations from the private section if they're declared there; re-add `heavyLoad()` as a thin forwarding call where it's currently used, or forward directly at the call site (`stock_.heavyLoad()`) — whichever reads more naturally is this step's implementer's call, since both are a one-line change.

- [ ] **Step 2: Construct `stock_` in `Session`'s constructor, in `Session.cpp`**

`Session::Session(const DataStore& data)`'s member-initializer list gains `stock_(data, player_, Narrator{...})`, where the four `Narrator` lambdas each forward to `this`'s existing private `sound()`/`toast()`/`message()`/`say()` helpers (e.g. `[this](const std::string& s) { sound(s); }`).

- [ ] **Step 3: Replace the 7 fields' direct access with `stock_.` calls across the six `Session*.cpp` files**

Mechanical replacements (no logic changes), grouped by file:

- `Session.cpp`: `resetCore()`'s item/cargo/tools/story/scrap/cables/ice reset block becomes `stock_.reset();`. `materialTarget()`'s body moves out (now called as `stock_.materialTarget(...)` wherever `Session::materialTarget` was called). `has()`, `takeItem()`, `heavyLoad()`, `pickup()`, `itemTile()` bodies are deleted; any remaining `Session` method that called them now calls `stock_.has(...)`, `stock_.takeItem(...)`, etc. `onArrive()`'s `for (const std::string& n : stored) cargo_[n]++;` becomes `for (const std::string& n : stored) stock_.addCargo(n);`. `npcAt`/`itemAt`'s `items_` loop becomes `stock_.items()`.
- `SessionCrew.cpp`: `scrap_ >= 2` → `stock_.scrap() >= 2`; `scrap_ -= 2` → `stock_.addScrap(-2)`.
- `SessionInteract.cpp`: every `items_` loop → `stock_.items()`; every `scrap_`/`cables_`/`ice_` read → `stock_.scrap()`/`stock_.cables()`/`stock_.ice()`; `tools_.insert("Cutter")` → `stock_.addTool("Cutter")`; `--cables_` → `stock_.addCables(-1)`.
- `SessionQuests.cpp`: every `scrap_`/`cables_`/`ice_` read → `stock_.scrap()`/`stock_.cables()`/`stock_.ice()`; `itemTile(...)` calls → `stock_.itemTile(...)`; `materialTarget(...)` calls → `stock_.materialTarget(...)`.
- `SessionSave.cpp`: `snapshot()`'s reads of `cargo_`, `scrap_`, `cables_`, `ice_`, `tools_`, `story_`, `items_` → the matching `stock_.` accessors (field names written to `SaveData` stay identical strings). `loadFrom()`'s writes (`cargo_[...] += ...`, `scrap_ = ...`, etc.) → `stock_.addCargo(...)`, a new direct-set path, or `stock_.reset()` followed by the same adds — pick whichever keeps the restored values identical to today's; `items_[k].taken = true` → `stock_.items()[k].taken = true` (non-const accessor).
- `SessionStory.cpp`: every `scrap_ -= N` / `cables_ -= N` / `ice_ -= N` → `stock_.addScrap(-N)` / `stock_.addCables(-N)` / `stock_.addIce(-N)`; `cargo_["Medical stock"]++` → `stock_.addCargo("Medical stock")`; `story_.count(...)` → `stock_.storyItems().count(...)`.

- [ ] **Step 4: Update `Session.h`'s public forwarding methods**

`scrap()`, `cables()`, `ice()`, `hasTool()`, `storyItems()`, `cargo()`, `items()`, `has()`, `purifierReady()`, `greenhouseReady()`, `beaconReady()`, `transmitterReadyToBuild()` — each now reads through `stock_.` instead of the deleted fields, same public signature as before.

- [ ] **Step 5: Run the full build and test suite**

Run: `build.bat test`
Expected: clean build, all self-test checks (Task 1's `Stockpile` section plus every pre-existing check, including the full real-rules playthrough to ending E1 and the reactor-confirm section from the prior commit) print `ok`, `PASSED: 0 failure(s)`.

- [ ] **Step 6: Run the playtest bot**

Run: `build\playtest.exe`
Expected: the same 12 endings as the last verified baseline (`E1 x5  E3 x1  F1 x3  F2 x1  F3 x1  F4 x1`).

- [ ] **Step 7: Commit**

```bash
git add src/logic/Session.h src/logic/Session.cpp src/logic/SessionCrew.cpp src/logic/SessionInteract.cpp src/logic/SessionQuests.cpp src/logic/SessionSave.cpp src/logic/SessionStory.cpp
git commit -m "Wire Stockpile into Session, remove the fields it replaces"
```
