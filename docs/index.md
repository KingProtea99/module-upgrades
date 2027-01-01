# Upgrades

Between rounds a player is offered three upgrades and takes one: faster boots, more health, a stronger blade. They add up over the match. For roguelikes, wave games and anything played in rounds.
- Version 0.1.0, engine 0.9 (0.9.74 or newer), no other source modules needed
- State: `upgrades::Upgrades`, one per player (whole numbers only: it is hashed, saved in snapshots and rewound like other state)
- Simulation: `sim/Upgrades.h` (rules), `sim/UpgradesSystem.h` (module composition), screen: `view/UpgradesView.h`
- UI: `modules/upgrades/ui/upgrade_offer.ui` (view model `upgrades::UpgradesVm`)

![The offer screen](images/offer.png)

## In the editor

[Modules] > upgrades > **Demo**, once the project's game code is built. Take cards round after round, reroll, skip or let the time run out, and watch what the upgrades add up to. The window ends with the code a game needs for it.

![The upgrades demo](images/demo.png)

## Writing upgrades

Copy `modules/upgrades/docs/examples/run.upgrades` to your project's `assets/upgrades/` and change it. A game can have several `.upgrades` files, with at most 32 upgrades in all.

```
@format upgrades 1

upgrade sharp_blade
  title Sharp blade
  about Your hits deal 15% more damage.
  maxStacks 5
  damage 15

upgrade twin_blades
  title Twin blades
  about A second blade: 40% more damage.
  rarity Epic
  needs sharp_blade
  damage 40
```

| Field | Meaning |
|---|---|
| `title`, `about` | The text itself, or a key of your strings files for a game in several languages. Without a title the card shows the upgrade's name |
| `icon` | A picture for the card, such as `ui/icons/boots.png` |
| `rarity` | `Common` (the default), `Rare`, `Epic` or `Legendary`. How often each of them comes is a number in the settings |
| `maxStacks` | How often a player can take it, 1 to 99 (1 when left out) |
| `firstRound` | It is offered from this round on |
| `needs` | It is offered only to players who have this upgrade |
| `excludes` | A player who has one of the two is not offered the other. Writing it in one of them is enough |
| `onlyGiven` | `true`: never in an offer. A flow row or the game gives it |
| `speed`, `maxHealth`, `damageTaken`, `damage` | What each stack changes, in percent from -100 to 1000: `speed 10` is 10% faster, `damageTaken -12` is 12% less damage |

Percents add up. Two stacks of `speed 10` and one of `speed -4` make 16% faster, whatever order they were taken in. An upgrade may also change nothing here: your game asks whether the player has it and does the rest (a double jump, a second weapon).

## Adding

```
tools\module.ps1 add -Project <your project> upgrades
```

A game made of composed modules needs only the next two sections. A game that calls the functions keeps the upgrades as a table, with the fields above:

```cpp
// sim/World.h
#include "upgrades/sim/Upgrades.h"
using upgrades::UpgradeRow;
MEALKIT_TABLE(UpgradeRow, "tables/upgrades.table", 0);
MEALKIT_FIELD(upgrades::Tuning, upgrades, {}, "Upgrades");     // in Tuning
MEALKIT_FIELD(upgrades::Upgrades, upgrades, {}, "Upgrades");   // in PlayerSlot
upgrades::Book book;                                           // in World, beside the tables (not state)

// At match start, with the loaded table
std::vector<std::string> errors;
if (!upgrades::compile(upgradeTable, book, errors)) ...        // log the errors: they name the upgrade and what is wrong
upgrades::seed(slot.upgrades, matchSeed, player);              // for each player

// When a round ends, for each player
upgrades::offer(slot.upgrades, book, tuning.upgrades, round, tick);

// Every tick, for each player: takes the first card when the time is up
upgrades::step(slot.upgrades, book, tick);

// Where the numbers count
speed *= upgrades::multiplier(slot.upgrades, upgrades::kSpeed);
damage *= upgrades::multiplier(attacker.upgrades, upgrades::kDamage) * upgrades::multiplier(victim.upgrades, upgrades::kDamageTaken);
if (upgrades::stacksOf(slot.upgrades, kDoubleJump)) ...        // kDoubleJump: upgradeTable.find("double_jump") from match start
```

`matchSeed` is the number your match starts with, the same on every peer. The same seed offers the same cards.

## The screen, and what a player presses

A press must reach the simulation as a confirmed command (`mealkit/sim/Commands.h`). A screen that changed the state itself would do so on one computer only, and the match would run apart. The module has the command, `UpgradePress`; your game sends it and reads it:

```cpp
// app/: every frame. `mine` is the upgrades::Upgrades of the player at this computer
#include "upgrades/view/UpgradesView.h"
upgrades::fill(vm, mine, book, upgradeTable, tick, ctx.strings);
std::optional<upgrades::UpgradePress> press = upgrades::press(mine, ctx.ui.actions());   // the buttons of the screen
if (ctx.actions.pressed("upgrade.1")) press = upgrades::pressed(mine, upgrades::PressKind::Pick, 0);
if (ctx.actions.pressed("upgrade.2")) press = upgrades::pressed(mine, upgrades::PressKind::Pick, 1);
if (ctx.actions.pressed("upgrade.3")) press = upgrades::pressed(mine, upgrades::PressKind::Pick, 2);
if (press) mealkit::sim::sendCommand(ctx.session, *press);

// sim/: at the start of World::step
mealkit::sim::forEachCommand(inputs, [&](const mealkit::sim::Command& c) {
    if (upgrades::UpgradePress p; c.read(p)) onUpgradePress(c.player, p);
});

void World::onUpgradePress(u32 player, const upgrades::UpgradePress& p) {
    upgrades::Upgrades& u = state.players[player].upgrades;
    if (!upgrades::isFor(p, u)) return;                        // the cards have changed since
    if (p.kind == upgrades::PressKind::Pick) upgrades::pick(u, book, p.choice);
    if (p.kind == upgrades::PressKind::Reroll) upgrades::reroll(u, book, tuning.upgrades);
    if (p.kind == upgrades::PressKind::Skip) upgrades::skip(u);
}
```

`upgrade.1` to `upgrade.3` are actions of your `input.bindings`, on the keys 1, 2 and 3 that the cards show. A command carries the number of the offer it was meant for. When the time runs out just before it arrives, it does nothing instead of taking a card of the next offer.

Open `modules/upgrades/ui/upgrade_offer.ui` as a screen and bind the view model. It shows itself while an offer is open, and the mouse, the arrow keys and a gamepad work on it. Once the arrow keys have moved to a card, the keyboard belongs to the screen: Enter takes the card, and 1, 2 and 3 do nothing until the mouse is used again. Copy the file to your project to change its look. The heading, the rarities and the buttons are in English and Korean; a line with the same key in your own strings file wins.

## Designer surface

System `upgrades`, for module composition (engine docs/MODULES.md "Composition"). Its upgrades are the files `assets/upgrades/*.upgrades`:

```
kind Pawn
  use upgrades
    pickTime 20
```

```
row round_over
when matchflow.roundEnd
run upgrades.offer
target All
amount 0

row blade_mark
when upgrades.picked
from twin_blades
run upgrades.give
with champion

row consolation
when upgrades.skipped
run upgrades.give
with swift_boots
```

The first row makes an offer to every player when a round ends. The second gives the upgrade `champion`, which is never offered, to whoever takes `twin_blades`. The third gives something to players who skip.

- `amount` of `offer` is the round, for `firstRound`. `amount 0` counts by itself: each offer is one round later than the last. Write it, because a row without `amount` means 1, and then every offer is for round 1.
- `target All` means the objects your game passed to `runner.setVisitors` this tick, as for the zones of `objects`.
- Upgrades belong to the object. When your game makes a new Pawn at every respawn, the new one has none. Then let the same Pawn come back, as `health` does with `respawn`.

| | |
|---|---|
| Attaches to | any object, usually `Pawn` |
| Numbers | `choices` (1 to 4), `rerolls` (in each offer), `pickTime` (seconds until the first card is taken, 0: it waits), `maxHealth` (without upgrades), `common`, `rare`, `epic`, `legendary` (weights) |
| Rows | `assets/upgrades/*.upgrades` |
| Scene objects | none |
| Events | `offered` (also after a reroll), `picked` (`from` picks one by name; its value, which multiplies the row's `amount`, is how many the player has now), `skipped` (an offer closed and nothing was taken), `nothing` (an offer was asked for and no upgrade is possible) |
| Actions | `offer` (`amount`: the round), `pick` (`amount`: 1 is the first card), `reroll`, `skip`, `give` and `take` (`with`: the upgrade, `amount`: how many), `clear` |
| Inputs | `speed`, `maxHealth`, `damageTaken`, `damage`: what they are before upgrades, from another system |
| Outputs | `speed`, `damageTaken`, `damage` (1 is normal), `maxHealth` (points) |
| UI bindings | `upgrades::UpgradesVm`: `open`, `round`, `timed`, `seconds`, `rerolls`, `canReroll`, `cards` (`title`, `about`, `icon`, `hasIcon`, `rarity`, `rarityText`, `stacks`, `stackable`, `key`) |
| Rule conditions and effects | none |

A weight says how often a rarity comes compared with the others. With 100 for `common` and 5 for `legendary`, one common upgrade is offered twenty times as often as one legendary upgrade. 0 turns a rarity off.

### Together with effects and health

`effects` has the outputs `speed`, `maxHealth` and `damageTaken` too, with the same meaning. When two systems of a kind have an output of the same name, the game reads the one that comes first in the file, and the other counts for nothing. So put `upgrades` first and let it take what `effects` gives:

```
kind Pawn
  use upgrades
    speed @effects.speed
    maxHealth @effects.maxHealth
    damageTaken @effects.damageTaken
  use effects
  use health
    maxHealth @upgrades.maxHealth
    damageTaken @upgrades.damageTaken
order
  effects
  upgrades
  health
  flow
```

Now a slowed player with faster boots gets both: half the speed and 10% more is 0.55. Health without upgrades is then the number in `effects`. Without `effects`, leave out its lines, and `maxHealth` of `upgrades` is that number.

`damage` is for your game: no module reads it. Multiply where a hit is made, whoever makes it:

```cpp
damage *= state.parts.value("Pawn", attacker.slot, "damage", 1.0f);
```

### Game code of a composed game

```cpp
#include "upgrades/sim/UpgradesSystem.h"
upgrades::seed(state.parts, "Pawn", pawnId.slot, matchSeed, player);               // at match start, after sync

// sim/: in forEachCommand, after runner.clearEvents() and before runner.step
if (upgrades::UpgradePress p; c.read(p)) upgrades::press(runner, state.parts, "Pawn", pawnOf(c.player), p, tick);

// app/: the screen
const upgrades::Files* files = runner.fileData<upgrades::Files>("upgrades");
const upgrades::Owner* owner = upgrades::ownerOf(state.parts, "Pawn", myPawn.slot);
if (files && owner) upgrades::fill(vm, owner->upgrades, files->book, files->table, tick, ctx.strings);
```

The app part sends presses as above, with `owner->upgrades` as `mine`. Without `seed` the first offer seeds itself from its tick and the object's slot. That is the same on every peer, but a match that always makes its first offer on the same tick always offers the same cards.

A mistake in a file is named with its line when the match starts. The editor doesn't start Play then, and a game exe runs without the composed systems. Changed numbers count at once while a match runs in the editor. Adding, removing, renaming or moving an upgrade starts every player over.

## Rules

- An offer shows each upgrade once. It shows fewer cards when fewer are possible, and doesn't open when none is.
- While an offer is open, another one is refused. With `pickTime 0` a player who never picks gets no further offers.
- A reroll shows other cards as long as there are some. It is refused, and not used up, when there is no other card. The time goes on.
- When the time is up the first card is taken, on exactly the same tick on every peer.
- `give` doesn't ask for `needs`, `excludes` or the round, only for `maxStacks`. It reports no event, so rows can't call each other in a circle.
- `take` leaves upgrades that needed the one that is gone.
- A card that becomes impossible while it is shown (the player was given its last stack) leaves the offer.
- `clear` is for a new run: no upgrades, round 0. The random numbers go on.
- Totals stay between 0 and 1000 times. `maxHealth` as an output is never below 1.

## Reference

| Function | What it does |
|---|---|
| `compile` | Rows to rules, with what is wrong in them |
| `seed` | A player's random numbers, at match start |
| `offer`, `pick`, `reroll`, `skip` | An offer from its beginning to its end |
| `step` | Every tick: the time limit |
| `give`, `take`, `clear` | Upgrades without an offer |
| `refresh` | After a changed `Book`: totals and the open offer |
| `stacksOf`, `total`, `multiplier` | What a player has and what it adds up to (`total` in thousandths) |
| `isOpen`, `remaining`, `canReroll`, `possible` | Queries |
| `UpgradePress`, `isFor` | A player's press as a command |
| `Files`, `ownerOf`, `seed`, `press` (`UpgradesSystem.h`) | The composed system's upgrades and their state, for rules and view code |
| `fill`, `press`, `pressed` (`UpgradesView.h`) | Values of the screen, and commands from it |

## Version history

- 0.1.1: the game text in Japanese, Chinese (Simplified and Traditional), Spanish, French, German and Brazilian Portuguese (machine translated)
- 0.1.0: first version
