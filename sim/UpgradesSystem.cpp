// Registers upgrades for module composition (docs/index.md "Designer surface"): each object it is on has its own upgrades and offers
#include "upgrades/sim/UpgradesSystem.h"

#include "mealkit/core/Hash.h"
#include "mealkit/core/SystemRegistry.h"
#include "mealkit/core/TextFormat.h"

namespace upgrades {
namespace {

using mealkit::systems::Components;
using mealkit::systems::Context;
using mealkit::systems::FileNames;
using mealkit::systems::kNoObject;
using mealkit::systems::SourceFile;

inline constexpr mealkit::text::Format kFormat{"upgrades", 1};
inline constexpr i32 kMost = 2000000000; // thousandths, within i32

enum Event : u32 { kOffered, kPicked, kSkipped, kNothing };
enum Action : u32 { kOffer, kPick, kReroll, kSkip, kGive, kTake, kClear };

bool read(Files& out, const std::vector<SourceFile>& files, FileNames& names, std::vector<std::string>& errors) {
    const size_t before = errors.size();
    std::vector<std::string> where; // of each upgrade, for what compile() finds
    for (const SourceFile& f : files) {
        std::vector<mealkit::text::Block> blocks;
        mealkit::text::readBlocks(f.text, kFormat, f.asset, "upgrade", blocks, errors);
        for (const mealkit::text::Block& b : blocks) {
            const std::string line = f.asset + "(" + std::to_string(b.line) + "): ";
            if (!b.args.empty()) errors.push_back(line + "'" + b.name + " " + b.args + "': an upgrade's name is one word");
            if (out.table.find(b.name) != mealkit::kNoRow) {
                errors.push_back(line + "another file has an upgrade '" + b.name + "' too");
                continue;
            }
            UpgradeRow row;
            std::string warnings;
            mealkit::reflect::fromText(mealkit::reflect::typeOf<UpgradeRow>(), &row, b.fields, &warnings);
            if (!warnings.empty()) errors.push_back(line + b.name + ": " + warnings);
            out.table.ids.push_back(b.name);
            out.table.rows.push_back(std::move(row));
            where.push_back(line);
        }
    }
    compile(out.table, out.book, errors, where);
    if (errors.size() != before) out.book = {}; // a broken set gives no upgrades rather than half of them
    mealkit::Hasher h;
    for (const std::string& id : out.table.ids) {
        h.bytes(id.data(), id.size() + 1);
        names.with.push_back(id);
        names.events.push_back(id);
    }
    out.numbering = static_cast<u32>(h.value ^ (h.value >> 32));
    return errors.size() == before;
}

// 1.0 as written in tuning, or given by another system, to thousandths
i32 fixedPoint(f32 v) {
    if (!(v > 0.0f)) return 0;
    return v < 2.0e6f ? static_cast<i32>(v * 1000.0f + 0.5f) : kMost; // const-ok: fixed-point scale
}

void defaults(Owner& o, const Tuning& t) {
    for (u32 s = 0; s < kStats; ++s)
        if (!(o.fed >> s & 1u)) o.base[s] = s == kMaxHealth ? fixedPoint(t.maxHealth) : kOne;
    o.fed = 0;
}

void attach(Context& c, Owner& o, u32) {
    o.files = c.dataAs<Files>().numbering;
    defaults(o, c.tuningAs<Tuning>());
}

// After anything that can close the offer without a pick: whoever waits for the player must hear of it
void tellClosed(Context& c, const Owner& o, u32 slot, bool wasOpen) {
    if (wasOpen && !isOpen(o.upgrades)) c.emit(kSkipped, slot);
}

void tellPicked(Context& c, const Owner& o, u32 slot, u32 upgrade) {
    c.emit(kPicked, slot, kNoObject, static_cast<f32>(stacksOf(o.upgrades, upgrade)), c.dataAs<Files>().table.ids[upgrade].c_str());
}

// Files edited while the match runs (solo play). New numbers count at once; upgrades added, removed or renamed are numbered
// differently, so the player starts over
void follow(Context& c, Owner& o, u32 slot) {
    const Files& files = c.dataAs<Files>();
    const bool wasOpen = isOpen(o.upgrades);
    if (o.files != files.numbering) {
        clear(o.upgrades);
        o.files = files.numbering;
    }
    refresh(o.upgrades, files.book);
    tellClosed(c, o, slot, wasOpen);
}

void stepAll(Context& c, Components<Owner> all) {
    const Files& files = c.dataAs<Files>();
    all.forEach([&](Owner& o, u32 slot) {
        defaults(o, c.tuningAs<Tuning>());
        follow(c, o, slot);
        const u32 taken = step(o.upgrades, files.book, c.tick);
        if (taken != kNone) tellPicked(c, o, slot, taken);
    });
}

// Before every step: the value comes from a system above this one (effects.speed)
void input(Owner& o, u32 index, f32 value) {
    o.base[index] = fixedPoint(value);
    o.fed |= 1u << index;
}

// An amount from a flow row as a whole number: 0 below 1 and for what is no number
u32 whole(f32 amount) {
    if (!(amount >= 1.0f)) return 0;
    return amount < 1.0e9f ? static_cast<u32>(amount) : 1000000000u; // const-ok: below u32's limit
}

bool act(Context& c, Owner& o, u32 slot, u32 action, f32 amount) {
    const Files& files = c.dataAs<Files>();
    const Tuning& t = c.tuningAs<Tuning>();
    follow(c, o, slot);
    Upgrades& u = o.upgrades;
    const u32 number = whole(amount);
    const bool wasOpen = isOpen(u);
    switch (action) {
    case kOffer: { // amount: the round, 0: the one after the last
        if (!(amount >= 0.0f)) return false;
        if (!u.seeded) seed(u, c.tick, slot); // a game that gives no seed: when the first offer comes differs from match to match
        const Offered result = offer(u, files.book, t, number, c.tick);
        if (result == Offered::Opened) c.emit(kOffered, slot);
        if (result == Offered::Nothing) c.emit(kNothing, slot);
        return result == Offered::Opened;
    }
    case kPick: { // amount: 1 is the first card
        const u32 taken = number ? pick(u, files.book, number - 1) : kNone;
        if (taken != kNone) tellPicked(c, o, slot, taken);
        return taken != kNone;
    }
    case kReroll:
        if (!reroll(u, files.book, t)) return false;
        c.emit(kOffered, slot);
        return true;
    case kSkip:
        if (!skip(u)) return false;
        c.emit(kSkipped, slot);
        return true;
    case kGive:
    case kTake: { // Context::name: which, amount: how many stacks
        const u32 upgrade = c.name ? files.table.find(c.name) : mealkit::kNoRow;
        const u32 changed = action == kGive ? give(u, files.book, upgrade, number) : take(u, files.book, upgrade, number);
        tellClosed(c, o, slot, wasOpen);
        return changed > 0;
    }
    case kClear:
        clear(u);
        tellClosed(c, o, slot, wasOpen);
        return true;
    default: return false;
    }
}

// maxHealth in points (at least 1), the others as multipliers
f32 output(const Owner& o, u32 index) {
    i64 v = static_cast<i64>(o.base[index]) * total(o.upgrades, index) / kOne;
    if (v > kMost) v = kMost;
    if (index == kMaxHealth && v < kOne) v = kOne;
    return static_cast<f32>(v) / static_cast<f32>(kOne);
}

} // namespace

MEALKIT_SYSTEM(upgrades, "upgrades") {
    system.component<Owner>();
    system.tuningType<Tuning>();
    system.files<Files, &read>("upgrades", ".upgrades");
    system.events = {"offered", "picked", "skipped", "nothing"};
    system.actions = {"offer", "pick", "reroll", "skip", "give", "take", "clear"};
    system.named = {"give", "take"};
    system.outputs = {"speed", "maxHealth", "damageTaken", "damage"}; // in Stat order
    system.inputs = {"speed", "maxHealth", "damageTaken", "damage"};
    system.onInit<Owner, &attach>();
    system.onStep<Owner, &stepAll>();
    system.onAct<Owner, &act>();
    system.onOutput<Owner, &output>();
    system.onInput<Owner, &input>();
}

} // namespace upgrades
