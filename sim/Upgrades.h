#pragma once

#include "mealkit/core/Random.h"
#include "mealkit/core/Reflect.h"
#include "mealkit/sim/Table.h"
#include "mealkit/sim/TickTimer.h"

#include <string>
#include <vector>

// Upgrades (docs/index.md): a player is offered a few upgrades and takes one, again and again over a match. What an upgrade is comes
// from rows (UpgradeRow); compile() turns them into a Book without strings, kept in the World beside its tables. The state (Upgrades)
// is one player's: what they have, the open offer and their own random numbers. It holds only integers, so it hashes, snapshots and
// rolls back like any other field. What the totals change is the game's job: it multiplies by multiplier().
namespace upgrades {

using mealkit::f32;
using mealkit::i32;
using mealkit::i64;
using mealkit::u32;
using mealkit::u64;
using mealkit::u8;

inline constexpr u32 kMaxUpgrades = 32;
inline constexpr u32 kMaxChoices = 4;
inline constexpr u32 kMaxStacks = 99;
inline constexpr u32 kMaxWeight = 1000000;
inline constexpr u32 kNone = 0xFFFFFFFFu;
inline constexpr i32 kOne = 1000; // 1.0: totals are whole thousandths

// ---------------------------------------------------------------- What a designer writes

MEALKIT_ENUM(Rarity, u8, Common, Rare, Epic, Legendary)
inline constexpr u32 kRarities = 4;

MEALKIT_STRUCT(UpgradeRow) {
    MEALKIT_VIEW_FIELD(std::string, title, "", "Title (or a strings key)");
    MEALKIT_VIEW_FIELD(std::string, about, "", "Description (or a strings key)");
    MEALKIT_VIEW_FIELD(std::string, icon, "", "Picture (ui/icons/boots.png, empty: none)");
    MEALKIT_FIELD(Rarity, rarity, Rarity::Common, "Rarity: how often it is offered, and the color of its card");
    MEALKIT_FIELD(u32, maxStacks, 1, "How often a player can take it (1 to 99)");
    MEALKIT_FIELD(u32, firstRound, 1, "Offered from this round on");
    MEALKIT_FIELD(std::string, needs, "", "Offered only to players who have this upgrade (empty: to everyone)");
    MEALKIT_FIELD(std::string, excludes, "", "A player can have only one of the two (empty: none)");
    MEALKIT_FIELD(bool, onlyGiven, false, "Never offered: the game or a flow row gives it");
    MEALKIT_FIELD(f32, speed, 0.0f, "Movement speed per stack (%)");
    MEALKIT_FIELD(f32, maxHealth, 0.0f, "Max health per stack (%)");
    MEALKIT_FIELD(f32, damageTaken, 0.0f, "Damage taken per stack (%, below 0: less)");
    MEALKIT_FIELD(f32, damage, 0.0f, "Damage dealt per stack (%)");
};

MEALKIT_STRUCT(Tuning) {
    MEALKIT_FIELD(u32, choices, 3, "Upgrades in an offer|range=1..4");
    MEALKIT_FIELD(u32, rerolls, 1, "Rerolls in each offer (0: none)");
    MEALKIT_FIELD(mealkit::Ticks, pickTime, {}, "The first one is taken after this long (s, 0: wait for the player)");
    MEALKIT_FIELD(f32, maxHealth, 100.0f, "Max health without upgrades|range=1..100000");
    MEALKIT_FIELD(u32, common, 100, "Weight of a common upgrade");
    MEALKIT_FIELD(u32, rare, 40, "Weight of a rare one");
    MEALKIT_FIELD(u32, epic, 15, "Weight of an epic one");
    MEALKIT_FIELD(u32, legendary, 5, "Weight of a legendary one (0: never offered)");
};

// ---------------------------------------------------------------- Rules used by the simulation (no strings, not state)

enum Stat : u32 { kSpeed, kMaxHealth, kDamageTaken, kDamage, kStats };

struct Def {
    Rarity rarity = Rarity::Common;
    u32 maxStacks = 1;
    u32 firstRound = 1;
    u32 needs = kNone;    // index of the upgrade
    u32 excludes = kNone; // works both ways
    bool onlyGiven = false;
    i32 change[kStats] = {}; // per stack, thousandths
};

struct Book {
    Def upgrade[kMaxUpgrades];
    u32 count = 0;
};

// ---------------------------------------------------------------- State

MEALKIT_STRUCT(Upgrades) {
    MEALKIT_ARRAY(u8, kMaxUpgrades, stacks, "Stacks per upgrade");
    MEALKIT_ARRAY(i32, kStats, change, "Speed, max health, damage taken, damage: all stacks together (thousandths)");
    MEALKIT_ARRAY(u8, kMaxChoices, choice, "Upgrades in the open offer");
    MEALKIT_FIELD(u32, choices, 0, "How many (0: no offer is open)");
    MEALKIT_FIELD(u32, pool, 0, "What this offer draws from, rerolls too (a bit per upgrade)");
    MEALKIT_FIELD(u32, offer, 0, "Number of the offer, another one whenever its cards change");
    MEALKIT_FIELD(u32, round, 0, "Round of the last offer");
    MEALKIT_FIELD(u32, rerolls, 0, "Rerolls left in this offer");
    MEALKIT_FIELD(mealkit::sim::TickTimer, deadline, {}, "The first one is taken at (0: it waits)");
    MEALKIT_FIELD(mealkit::Pcg32, rng, {}, "Random numbers");
    MEALKIT_FIELD(bool, seeded, false, "seed() was called");
};

// A player's press on the offer, sent as a confirmed command (mealkit/sim/Commands.h). It names the offer it was meant for: a press that
// arrives after the cards changed (the time ran out, a reroll) does nothing instead of taking another card.
MEALKIT_ENUM(PressKind, u32, Pick, Reroll, Skip)

MEALKIT_STRUCT(UpgradePress) {
    MEALKIT_FIELD(u32, offer, 0, "Upgrades::offer when it was pressed");
    MEALKIT_FIELD(PressKind, kind, PressKind::Pick, "What was pressed");
    MEALKIT_FIELD(u32, choice, 0, "Pick: which card (0: the first)");
};

// ---------------------------------------------------------------- Loading

namespace detail {

// "-12.5" percent to thousandths. false: not a number, or out of range
inline bool thousandths(f32 percent, i32& out) {
    if (!(percent >= -100.0f && percent <= 1000.0f)) return false;      // const-ok: what a stack may change
    out = static_cast<i32>(percent * 10.0f + (percent < 0 ? -0.5f : 0.5f)); // const-ok: a percent is 10 thousandths
    return true;
}

} // namespace detail

// Rows to a Book, at match start. Problems go to errors as "<name>: message", with where[i] in front when there is one ("a.upgrades(3): ").
// false leaves the book empty: no upgrades rather than half of them.
inline bool compile(const mealkit::sim::Table<UpgradeRow>& table, Book& book, std::vector<std::string>& errors, const std::vector<std::string>& where = {}) {
    book = {};
    if (table.size() > kMaxUpgrades) {
        errors.push_back("upgrades: " + std::to_string(table.size()) + " upgrades, at most " + std::to_string(kMaxUpgrades));
        return false;
    }
    bool ok = true;
    const auto problem = [&](u32 i, const std::string& message) {
        errors.push_back((i < where.size() ? where[i] : std::string()) + table.id(i) + ": " + message);
        ok = false;
    };
    book.count = table.size();
    for (u32 i = 0; i < book.count; ++i) {
        const UpgradeRow& row = table[i];
        Def& d = book.upgrade[i];
        d.rarity = row.rarity;
        d.maxStacks = row.maxStacks;
        d.firstRound = row.firstRound;
        d.onlyGiven = row.onlyGiven;
        if (static_cast<u32>(row.rarity) >= kRarities) problem(i, "unknown rarity");
        if (row.maxStacks < 1 || row.maxStacks > kMaxStacks) problem(i, "maxStacks must be 1 to " + std::to_string(kMaxStacks));
        const f32 percent[kStats] = {row.speed, row.maxHealth, row.damageTaken, row.damage};
        static constexpr const char* kNames[kStats] = {"speed", "maxHealth", "damageTaken", "damage"};
        for (u32 s = 0; s < kStats; ++s)
            if (!detail::thousandths(percent[s], d.change[s])) problem(i, std::string(kNames[s]) + " must be -100 to 1000 (%)");
        const auto other = [&](const char* field, const std::string& name, u32& out) {
            if (name.empty()) return;
            out = table.find(name);
            if (out == mealkit::kNoRow) problem(i, std::string(field) + " unknown upgrade '" + name + "'");
            else if (out == i) problem(i, std::string(field) + " itself");
        };
        other("needs", row.needs, d.needs);
        other("excludes", row.excludes, d.excludes);
    }
    // What no player could ever be offered
    const bool named = ok; // every needs and excludes is an upgrade
    for (u32 i = 0; named && i < book.count; ++i) {
        u32 at = book.upgrade[i].needs;
        bool apart = false;
        for (u32 steps = 0; at != kNone && steps < book.count && !apart; ++steps) {
            apart = book.upgrade[i].excludes == at || book.upgrade[at].excludes == i;
            if (apart) problem(i, "needs '" + table.id(at) + "', which it can't be together with");
            at = book.upgrade[at].needs;
        }
        if (at != kNone && !apart) problem(i, "waits for itself (follow the 'needs' upgrades)");
    }
    if (!ok) book = {};
    return ok;
}

// ---------------------------------------------------------------- Questions

inline bool isOpen(const Upgrades& u) { return u.choices > 0; }
inline u32 stacksOf(const Upgrades& u, u32 upgrade) { return upgrade < kMaxUpgrades ? u.stacks[upgrade] : 0; }
// The press is about the cards that are shown now
inline bool isFor(const UpgradePress& press, const Upgrades& u) { return isOpen(u) && press.offer == u.offer; }
// Ticks until the first card is taken (0: the offer waits, or none is open)
inline u32 remaining(const Upgrades& u, u32 tick) { return isOpen(u) ? u.deadline.remaining(tick) : 0; }

// One total in thousandths, 1000 = unchanged. The percents of all stacks are added up, so the order they were taken in doesn't matter
inline i32 total(const Upgrades& u, u32 stat) {
    if (stat >= kStats) return kOne;
    const i64 v = static_cast<i64>(kOne) + u.change[stat];
    return v < 0 ? 0 : v > 1000 * kOne ? 1000 * kOne : static_cast<i32>(v);
}
// The same for the game's rules: speed * multiplier(u, kSpeed)
inline f32 multiplier(const Upgrades& u, u32 stat) { return static_cast<f32>(total(u, stat)) / static_cast<f32>(kOne); }

// The player could take one more of it now: below its most stacks, has what it needs and nothing it excludes
inline bool possible(const Upgrades& u, const Book& book, u32 upgrade) {
    if (upgrade >= book.count) return false;
    const Def& d = book.upgrade[upgrade];
    if (u.stacks[upgrade] >= d.maxStacks) return false;
    if (d.needs != kNone && !stacksOf(u, d.needs)) return false;
    if (d.excludes != kNone && stacksOf(u, d.excludes)) return false;
    for (u32 i = 0; i < book.count; ++i)
        if (u.stacks[i] && book.upgrade[i].excludes == upgrade) return false;
    return true;
}

// A reroll is left and there is a card to show that isn't shown now
inline bool canReroll(const Upgrades& u, const Book& book) {
    if (!isOpen(u) || !u.rerolls) return false;
    for (u32 i = 0; i < book.count; ++i) {
        bool shown = false;
        for (u32 c = 0; c < u.choices && c < kMaxChoices; ++c) shown |= u.choice[c] == i;
        if (!shown && (u.pool >> i & 1u) && possible(u, book, i)) return true;
    }
    return false;
}

inline u32 weightOf(const Tuning& t, Rarity rarity) {
    const u32 weights[kRarities] = {t.common, t.rare, t.epic, t.legendary};
    const u32 w = static_cast<u32>(rarity) < kRarities ? weights[static_cast<u32>(rarity)] : 0;
    return w < kMaxWeight ? w : kMaxWeight;
}

// ---------------------------------------------------------------- Rules

namespace detail {

// Draws from the pool by weight without putting back. `last` (a bit per upgrade) are drawn only when there are not enough others
inline void draw(Upgrades& u, const Book& book, const Tuning& t, u32 last) {
    u32 from = 0;
    for (u32 i = 0; i < book.count; ++i)
        if ((u.pool >> i & 1u) && possible(u, book, i)) from |= 1u << i;
    const auto weight = [&](u32 i) { // never 0: a rarity turned off while the offer is open
        const u32 w = weightOf(t, book.upgrade[i].rarity);
        return w ? w : 1u;
    };
    const u32 wanted = t.choices < 1 ? 1 : t.choices > kMaxChoices ? kMaxChoices : t.choices;
    u.choices = 0;
    u.choice = {};
    for (const u32 group : {from & ~last, from & last}) {
        u32 left = group;
        while (left && u.choices < wanted) {
            u32 sum = 0; // at most 32 * kMaxWeight
            for (u32 i = 0; i < book.count; ++i)
                if (left >> i & 1u) sum += weight(i);
            u32 roll = u.rng.below(sum), at = 0;
            for (u32 i = 0; i < book.count; ++i) {
                if (!(left >> i & 1u)) continue;
                at = i;
                if (roll < weight(i)) break;
                roll -= weight(i);
            }
            u.choice[u.choices++] = static_cast<u8>(at);
            left &= ~(1u << at);
        }
    }
    ++u.offer;
}

inline void close(Upgrades& u) {
    u.choices = 0;
    u.choice = {};
    u.pool = 0;
    u.rerolls = 0;
    u.deadline = {};
}

} // namespace detail

// Works out the totals and takes cards that are not possible any more out of the open offer. give, take and pick do it themselves; call it
// after a changed Book. An offer without cards closes.
inline void refresh(Upgrades& u, const Book& book) {
    u.change = {};
    for (u32 i = 0; i < kMaxUpgrades; ++i) {
        const u32 most = i < book.count ? book.upgrade[i].maxStacks : 0;
        if (u.stacks[i] > most) u.stacks[i] = static_cast<u8>(most);
        for (u32 s = 0; u.stacks[i] && s < kStats; ++s) u.change[s] += book.upgrade[i].change[s] * static_cast<i32>(u.stacks[i]);
    }
    if (!isOpen(u)) return;
    u32 kept = 0;
    for (u32 c = 0; c < u.choices; ++c)
        if (possible(u, book, u.choice[c])) u.choice[kept++] = u.choice[c];
    if (kept == u.choices) return;
    for (u32 c = kept; c < kMaxChoices; ++c) u.choice[c] = 0;
    u.choices = kept;
    ++u.offer; // the cards moved: presses under way were meant for others
    if (!kept) detail::close(u);
}

// Gives the player their own random numbers. Once at match start, with a number that is the same on every peer and new for every match
inline void seed(Upgrades& u, u64 matchSeed, u32 player) {
    u.rng = mealkit::Pcg32(matchSeed, player);
    u.seeded = true;
}

enum class Offered : u8 { Refused, Opened, Nothing }; // Refused: one is still open. Nothing: no upgrade is possible, no offer opens

// Opens an offer for `round` (0: the one after the last). It shows fewer cards when fewer are possible.
inline Offered offer(Upgrades& u, const Book& book, const Tuning& t, u32 round, u32 tick) {
    if (isOpen(u)) return Offered::Refused;
    u.round = round ? round : u.round == kNone ? kNone : u.round + 1;
    for (u32 i = 0; i < book.count; ++i) {
        const Def& d = book.upgrade[i];
        if (!d.onlyGiven && u.round >= d.firstRound && weightOf(t, d.rarity) && possible(u, book, i)) u.pool |= 1u << i;
    }
    if (!u.pool) return Offered::Nothing;
    detail::draw(u, book, t, 0);
    u.rerolls = t.rerolls;
    if (const u32 time = t.pickTime.value) u.deadline.start(tick, time < 0x40000000u ? time : 0x40000000u); // the tick must not wrap around
    return Offered::Opened;
}

// Takes a card of the open offer (0: the first) and closes it. The upgrade's index, kNone if there is no such card
inline u32 pick(Upgrades& u, const Book& book, u32 choice) {
    if (choice >= u.choices || choice >= kMaxChoices) return kNone;
    const u32 upgrade = u.choice[choice];
    if (!possible(u, book, upgrade)) return kNone;
    ++u.stacks[upgrade];
    detail::close(u);
    refresh(u, book);
    return upgrade;
}

// New cards for the open offer. The ones shown now come back only when there are not enough others. The time goes on.
inline bool reroll(Upgrades& u, const Book& book, const Tuning& t) {
    if (!canReroll(u, book)) return false;
    --u.rerolls;
    u32 shown = 0;
    for (u32 c = 0; c < u.choices && c < kMaxChoices; ++c) shown |= 1u << (u.choice[c] % kMaxUpgrades);
    detail::draw(u, book, t, shown);
    return true;
}

// Closes the open offer, nothing is taken
inline bool skip(Upgrades& u) {
    if (!isOpen(u)) return false;
    detail::close(u);
    return true;
}

// Adds stacks without an offer, up to the most. needs and excludes are not asked. How many were added
inline u32 give(Upgrades& u, const Book& book, u32 upgrade, u32 count = 1) {
    if (upgrade >= book.count) return 0;
    const u32 room = book.upgrade[upgrade].maxStacks - u.stacks[upgrade];
    const u32 added = count < room ? count : room;
    u.stacks[upgrade] = static_cast<u8>(u.stacks[upgrade] + added);
    if (added) refresh(u, book);
    return added;
}

// Takes stacks away. Upgrades that need this one stay. How many were taken
inline u32 take(Upgrades& u, const Book& book, u32 upgrade, u32 count = 1) {
    if (upgrade >= book.count) return 0;
    const u32 taken = count < u.stacks[upgrade] ? count : u.stacks[upgrade];
    u.stacks[upgrade] = static_cast<u8>(u.stacks[upgrade] - taken);
    if (taken) refresh(u, book);
    return taken;
}

// Back to nothing, for a new run: no upgrades, no offer, round 0. The random numbers go on, so the next run is offered others.
inline void clear(Upgrades& u) {
    detail::close(u);
    u.stacks = {};
    u.change = {};
    u.round = 0;
}

// Once per tick: takes the first card when the time is up. Its index, kNone otherwise
inline u32 step(Upgrades& u, const Book& book, u32 tick) {
    if (!isOpen(u) || !u.deadline.readyTick || !u.deadline.ready(tick)) return kNone;
    return pick(u, book, 0);
}

} // namespace upgrades
