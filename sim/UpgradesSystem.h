#pragma once

#include "upgrades/sim/Upgrades.h"

#include "mealkit/core/Composition.h"

// The registered system (sim/UpgradesSystem.cpp, docs/index.md "Designer surface"): its upgrades are the project's assets/upgrades/*.upgrades files
namespace upgrades {

// What the files hold. Rules and view code read it with runner.fileData<upgrades::Files>("upgrades")
struct Files {
    mealkit::sim::Table<UpgradeRow> table; // files in name order, upgrades in file order
    Book book;
    u32 numbering = 0; // changes when upgrades are numbered differently
};

// State of one object
MEALKIT_STRUCT(Owner) {
    MEALKIT_FIELD(Upgrades, upgrades, {}, "Upgrades");
    MEALKIT_ARRAY(i32, kStats, base, "Speed, max health, damage taken, damage before upgrades (thousandths)");
    MEALKIT_FIELD(u32, fed, 0, "Which of them another system gave this tick (a bit each)");
    MEALKIT_FIELD(u32, files, 0, "Which upgrade files the numbers belong to (edited ones start over)");
};

inline const Owner* ownerOf(const mealkit::systems::ComponentStore& parts, const char* kind, u32 slot) {
    return parts.find<Owner>(kind, slot, "upgrades");
}

// Once at match start: with the match's seed every match offers something else
inline bool seed(mealkit::systems::ComponentStore& parts, const char* kind, u32 slot, u64 matchSeed, u32 player) {
    Owner* owner = parts.edit<Owner>(kind, slot, "upgrades");
    if (owner) seed(owner->upgrades, matchSeed, player);
    return owner != nullptr;
}

// The game's command handler calls this for the object of the player who sent the press (World::step, before the systems step).
// false: nothing to do for this press
template <class IdT>
bool press(mealkit::systems::Runner& systems, mealkit::systems::ComponentStore& parts, const char* kind, IdT id, const UpgradePress& in, u32 tick) {
    const Owner* owner = ownerOf(parts, kind, id.slot);
    if (!owner || !isFor(in, owner->upgrades)) return false;
    switch (in.kind) {
    case PressKind::Pick: return in.choice < kMaxChoices && systems.act(parts, kind, id, "upgrades", "pick", static_cast<f32>(in.choice + 1), tick);
    case PressKind::Reroll: return systems.act(parts, kind, id, "upgrades", "reroll", 1.0f, tick);
    case PressKind::Skip: return systems.act(parts, kind, id, "upgrades", "skip", 1.0f, tick);
    }
    return false;
}

} // namespace upgrades
