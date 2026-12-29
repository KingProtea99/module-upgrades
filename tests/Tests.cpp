// Upgrades module tests: loading and its problems, offers (what may be shown, weights, seeds), picking, rerolls, the time limit, giving and
// taking, totals, snapshots and hashing, the registered system in a composition with flow rows, the cards' values, the example files.
#include "upgrades/sim/Upgrades.h"
#include "upgrades/sim/UpgradesSystem.h"
#include "upgrades/view/UpgradesView.h"

#include "mealkit/core/Composition.h"
#include "mealkit/core/Hash.h"
#include "mealkit/platform/Paths.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <type_traits>

static int g_failed = 0;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::printf("%s(%d): FAIL %s\n", __FILE__, __LINE__, #x);                                                  \
            ++g_failed;                                                                                                \
        }                                                                                                              \
    } while (0)

using namespace upgrades;
namespace sys = mealkit::systems;
using UpgradeTable = mealkit::sim::Table<UpgradeRow>;
using mealkit::reflect::hashOf;

static_assert(std::is_trivially_copyable_v<Upgrades> && std::is_trivially_copyable_v<Owner> && std::is_trivially_copyable_v<UpgradePress>);
static_assert(!mealkit::reflect::hasStringField<Owner>());

static const f32 kNan = std::numeric_limits<f32>::quiet_NaN();
static const f32 kInf = std::numeric_limits<f32>::infinity();

struct FakeStrings {
    std::map<std::string, std::string, std::less<>> lines;
    bool has(std::string_view k) const { return lines.find(k) != lines.end(); }
    const std::string& get(std::string_view k) const { return lines.find(k)->second; }
};

static std::string readAll(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream out;
    out << in.rdbuf();
    return out.str();
}

static UpgradeRow& add(UpgradeTable& t, const char* id, u32 maxStacks = 1) {
    t.ids.push_back(id);
    t.rows.emplace_back();
    t.rows.back().maxStacks = maxStacks;
    return t.rows.back();
}

static Book bookOf(const UpgradeTable& t) {
    Book book;
    std::vector<std::string> errors;
    CHECK(compile(t, book, errors) && errors.empty());
    for (const std::string& e : errors) std::printf("%s\n", e.c_str());
    return book;
}

static bool mentions(const std::vector<std::string>& errors, const char* text) {
    for (const std::string& e : errors)
        if (e.find(text) != std::string::npos) return true;
    return false;
}

static bool shows(const Upgrades& u, u32 upgrade) {
    for (u32 c = 0; c < u.choices; ++c)
        if (u.choice[c] == upgrade) return true;
    return false;
}

static bool distinct(const Upgrades& u) {
    for (u32 a = 0; a < u.choices; ++a)
        for (u32 b = 0; b < a; ++b)
            if (u.choice[a] == u.choice[b]) return false;
    return true;
}

static void loading() {
    UpgradeTable ok;
    add(ok, "boots", 5).speed = 10.0f;
    UpgradeRow& wings = add(ok, "wings");
    wings.needs = "boots";
    wings.excludes = "plates";
    wings.rarity = Rarity::Epic;
    wings.firstRound = 3;
    UpgradeRow& plates = add(ok, "plates", kMaxStacks);
    plates.damageTaken = -12.34f;
    plates.maxHealth = 1000.0f;
    plates.damage = -100.0f;
    const Book book = bookOf(ok);
    CHECK(book.count == 3 && book.upgrade[1].needs == 0 && book.upgrade[1].excludes == 2 && book.upgrade[0].needs == kNone);
    CHECK(book.upgrade[1].rarity == Rarity::Epic && book.upgrade[1].firstRound == 3 && book.upgrade[2].maxStacks == 99);
    CHECK(book.upgrade[0].change[kSpeed] == 100 && book.upgrade[2].change[kDamageTaken] == -123); // rounded to a tenth of a percent
    CHECK(book.upgrade[2].change[kMaxHealth] == 10000 && book.upgrade[2].change[kDamage] == -1000);

    UpgradeTable bad;
    add(bad, "none", 0);
    add(bad, "many", 100);
    add(bad, "lost").needs = "nowhere";
    add(bad, "alone").excludes = "nobody";
    add(bad, "self").needs = "self";
    add(bad, "against").excludes = "against";
    add(bad, "nan").speed = kNan;
    add(bad, "big").maxHealth = 1000.5f;
    add(bad, "low").damageTaken = -101.0f;
    add(bad, "endless").damage = kInf;
    add(bad, "odd").rarity = static_cast<Rarity>(9);
    Book out = book;
    std::vector<std::string> errors;
    CHECK(!compile(bad, out, errors) && out.count == 0 && errors.size() == 11);
    CHECK(mentions(errors, "none: maxStacks must be 1 to 99") && mentions(errors, "many: maxStacks must be 1 to 99"));
    CHECK(mentions(errors, "lost: needs unknown upgrade 'nowhere'") && mentions(errors, "alone: excludes unknown upgrade 'nobody'"));
    CHECK(mentions(errors, "self: needs itself") && mentions(errors, "against: excludes itself"));
    CHECK(mentions(errors, "nan: speed must be -100 to 1000 (%)") && mentions(errors, "big: maxHealth must be -100 to 1000 (%)"));
    CHECK(mentions(errors, "low: damageTaken must be") && mentions(errors, "endless: damage must be") && mentions(errors, "odd: unknown rarity"));

    // What no player could ever get: a ring, and one that needs what it excludes (from either side, also further up)
    UpgradeTable ring;
    add(ring, "a").needs = "c";
    add(ring, "b").needs = "a";
    add(ring, "c").needs = "b";
    add(ring, "root").excludes = "leaf";
    add(ring, "stem").needs = "root";
    add(ring, "leaf").needs = "stem";
    errors.clear();
    CHECK(!compile(ring, out, errors, {"f(1): ", "f(2): "}) && errors.size() == 4);
    CHECK(mentions(errors, "f(1): a: waits for itself") && mentions(errors, "f(2): b: waits for itself") && errors[2].rfind("c: waits for itself", 0) == 0);
    CHECK(mentions(errors, "leaf: needs 'root', which it can't be together with"));

    UpgradeTable many;
    for (u32 i = 0; i < kMaxUpgrades; ++i) add(many, ("u" + std::to_string(i)).c_str());
    CHECK(bookOf(many).count == 32);
    add(many, "last");
    errors.clear();
    CHECK(!compile(many, out, errors) && errors.size() == 1 && errors[0] == "upgrades: 33 upgrades, at most 32");
}

static void offers() {
    UpgradeTable t;
    add(t, "a", 2);
    add(t, "b");
    add(t, "after_a").needs = "a";
    add(t, "not_b").excludes = "b";
    add(t, "late").firstRound = 3;
    add(t, "gift").onlyGiven = true;
    const Book book = bookOf(t);
    Tuning tuning;
    tuning.choices = 4;

    // Only what this player may have in this round, each once; fewer when fewer are possible
    Upgrades u;
    seed(u, 7, 0);
    CHECK(!isOpen(u) && pick(u, book, 0) == kNone && !skip(u) && !reroll(u, book, tuning) && step(u, book, 0) == kNone);
    CHECK(offer(u, book, tuning, 1, 10) == Offered::Opened && u.choices == 3 && u.round == 1 && distinct(u));
    CHECK(shows(u, 0) && shows(u, 1) && shows(u, 3) && u.offer == 1 && u.rerolls == 1 && u.deadline.readyTick == 0);

    // An open offer stays: a second one is refused and changes nothing
    const u64 before = hashOf(u);
    CHECK(offer(u, book, tuning, 9, 11) == Offered::Refused && hashOf(u) == before);
    CHECK(pick(u, book, 3) == kNone && pick(u, book, kNone) == kNone && hashOf(u) == before);

    // Taking one closes the offer; needs and excludes count from then on, in both directions
    u32 b = 0;
    while (u.choice[b] != 1) ++b;
    CHECK(pick(u, book, b) == 1 && stacksOf(u, 1) == 1 && !isOpen(u) && u.rerolls == 0 && pick(u, book, 0) == kNone);
    CHECK(!possible(u, book, 1) && !possible(u, book, 3) && !possible(u, book, 2) && possible(u, book, 0));
    CHECK(offer(u, book, tuning, 0, 20) == Offered::Opened && u.round == 2 && u.choices == 1 && u.choice[0] == 0); // round 0: the next one
    CHECK(pick(u, book, 0) == 0 && offer(u, book, tuning, 0, 30) == Offered::Opened && u.round == 3 && u.choices == 3);
    CHECK(shows(u, 0) && shows(u, 2) && shows(u, 4) && !shows(u, 5)); // the late one is there, the gift never
    CHECK(skip(u) && !isOpen(u) && stacksOf(u, 0) == 1);
    Upgrades other;
    give(other, book, 3);
    CHECK(!possible(other, book, 1)); // not_b was taken first

    // Nothing left: no offer opens
    give(u, book, 0);
    give(u, book, 2);
    give(u, book, 4);
    const u32 number = u.offer;
    CHECK(offer(u, book, tuning, 50, 40) == Offered::Nothing && !isOpen(u) && u.offer == number && u.round == 50);
    Upgrades empty;
    CHECK(offer(empty, Book{}, tuning, 1, 0) == Offered::Nothing && step(empty, Book{}, 5) == kNone && pick(empty, Book{}, 0) == kNone);

    // A rarity without weight is not offered; huge weights and counts stay within bounds
    Tuning odd;
    odd.common = 0;
    Upgrades v;
    CHECK(offer(v, book, odd, 1, 0) == Offered::Nothing);
    odd.common = 0xFFFFFFFFu;
    odd.choices = 0xFFFFFFFFu;
    odd.rerolls = 0xFFFFFFFFu;
    odd.pickTime.value = 0xFFFFFFFFu;
    CHECK(weightOf(odd, Rarity::Common) == kMaxWeight && weightOf(odd, static_cast<Rarity>(77)) == 0);
    CHECK(offer(v, book, odd, 0xFFFFFFFFu, 100) == Offered::Opened && v.choices == 4 && distinct(v) && step(v, book, 101) == kNone);
    CHECK(skip(v) && offer(v, book, odd, 0, 0) == Offered::Opened && v.round == 0xFFFFFFFFu); // the round stops at its limit
    CHECK(skip(v));
    odd.choices = 0;
    CHECK(offer(v, book, odd, 1, 0) == Offered::Opened && v.choices == 1);
}

static void weights() {
    UpgradeTable t;
    for (u32 i = 0; i < 4; ++i) add(t, ("r" + std::to_string(i)).c_str(), kMaxStacks).rarity = static_cast<Rarity>(i);
    const Book book = bookOf(t);
    Tuning tuning; // 100, 40, 15, 5
    tuning.choices = 1;
    Upgrades u;
    seed(u, 1234, 3);
    u32 times[4] = {};
    for (u32 i = 0; i < 16000; ++i) {
        CHECK(offer(u, book, tuning, 1, i) == Offered::Opened);
        ++times[u.choice[0]];
        skip(u);
    }
    // 160 weights in all: 10000, 4000, 1500 and 500 expected
    CHECK(times[0] > 9700 && times[0] < 10300 && times[1] > 3800 && times[1] < 4200 && times[2] > 1380 && times[2] < 1620 && times[3] > 430 && times[3] < 570);

    // The same seed and player: the same cards. Another player or match: others
    const auto drawn = [&](u64 matchSeed, u32 player) {
        UpgradeTable wide;
        for (u32 i = 0; i < kMaxUpgrades; ++i) add(wide, ("u" + std::to_string(i)).c_str());
        const Book all = bookOf(wide);
        Upgrades x;
        seed(x, matchSeed, player);
        offer(x, all, Tuning{}, 1, 0);
        return u32{x.choice[0]} | u32{x.choice[1]} << 8 | u32{x.choice[2]} << 16;
    };
    CHECK(drawn(99, 0) == drawn(99, 0) && drawn(99, 0) != drawn(99, 1) && drawn(99, 0) != drawn(100, 0));
    CHECK(drawn(99, 0) == 722969u); // on every platform
}

static void rerolls() {
    UpgradeTable t;
    for (u32 i = 0; i < 8; ++i) add(t, ("u" + std::to_string(i)).c_str());
    Book book = bookOf(t);
    Tuning tuning;
    tuning.rerolls = 3;
    tuning.pickTime.value = 50;
    Upgrades u;
    offer(u, book, tuning, 1, 100);
    const Upgrades first = u;
    CHECK(canReroll(u, book) && reroll(u, book, tuning) && u.choices == 3 && distinct(u) && u.rerolls == 2 && u.offer == first.offer + 1);
    for (u32 c = 0; c < 3; ++c) CHECK(!shows(first, u.choice[c])); // 5 others are there: none comes back
    CHECK(u.deadline.readyTick == 150); // the time goes on
    CHECK(reroll(u, book, tuning) && reroll(u, book, tuning) && u.rerolls == 0 && !reroll(u, book, tuning) && u.offer == first.offer + 3);

    // 4 possible, 3 shown: the one other comes first, then two of the old ones
    book.count = 4;
    Upgrades few;
    offer(few, book, tuning, 1, 0);
    u32 missing = 0;
    while (shows(few, missing)) ++missing;
    CHECK(reroll(few, book, tuning) && few.choice[0] == missing && few.choices == 3 && distinct(few));

    // What is possible may change while the cards are shown: the others are asked again
    book.count = 4;
    Upgrades given;
    offer(given, book, tuning, 1, 0);
    u32 other = 0;
    while (shows(given, other)) ++other;
    give(given, book, other);
    CHECK(given.choices == 3 && !canReroll(given, book) && !reroll(given, book, tuning));

    // A rarity turned off in the editor meanwhile: the open offer still works
    Tuning off = tuning;
    off.common = 0;
    book.count = 8;
    Upgrades open;
    offer(open, book, tuning, 1, 0);
    CHECK(reroll(open, book, off) && open.choices == 3 && distinct(open));

    // Nothing else to show: refused, and the reroll isn't used up
    book.count = 3;
    Upgrades same;
    offer(same, book, tuning, 1, 0);
    const u64 before = hashOf(same);
    CHECK(!canReroll(same, book) && !reroll(same, book, tuning) && same.rerolls == 3 && hashOf(same) == before);
}

static void timeLimit() {
    UpgradeTable t;
    for (u32 i = 0; i < 6; ++i) add(t, ("u" + std::to_string(i)).c_str(), 9);
    const Book book = bookOf(t);
    Tuning tuning;
    tuning.pickTime.value = 30;
    Upgrades u;
    offer(u, book, tuning, 1, 0); // from tick 0 on
    const u32 first = u.choice[0];
    CHECK(remaining(u, 0) == 30 && remaining(u, 29) == 1 && step(u, book, 29) == kNone && isOpen(u));
    CHECK(step(u, book, 30) == first && stacksOf(u, first) == 1 && !isOpen(u) && step(u, book, 31) == kNone && remaining(u, 31) == 0);
    offer(u, book, tuning, 2, 100);
    CHECK(pick(u, book, 1) != kNone && step(u, book, 130) == kNone && step(u, book, 200) == kNone); // picked in time
    tuning.pickTime.value = 0;
    offer(u, book, tuning, 3, 300);
    CHECK(step(u, book, 0xFFFFFFFFu) == kNone && isOpen(u) && remaining(u, 300) == 0); // waits for good
}

static void totals() {
    UpgradeTable t;
    UpgradeRow& boots = add(t, "boots", 5);
    boots.speed = 10.0f;
    UpgradeRow& plates = add(t, "plates", 3);
    plates.damageTaken = -12.5f;
    plates.speed = -4.0f;
    UpgradeRow& curse = add(t, "curse", 99);
    curse.speed = -100.0f;
    curse.damage = 1000.0f;
    Book book = bookOf(t);
    Upgrades u;
    CHECK(total(u, kSpeed) == 1000 && multiplier(u, kDamage) == 1.0f && total(u, 99) == 1000); // nothing taken: unchanged, also without refresh
    CHECK(give(u, book, 0, 2) == 2 && total(u, kSpeed) == 1200);
    CHECK(give(u, book, 1) == 1 && total(u, kSpeed) == 1160 && total(u, kDamageTaken) == 875 && multiplier(u, kDamageTaken) == 0.875f);
    CHECK(give(u, book, 0, 0xFFFFFFFFu) == 3 && stacksOf(u, 0) == 5 && give(u, book, 0) == 0 && total(u, kSpeed) == 1460);

    // The order they were taken in doesn't matter
    Upgrades v;
    give(v, book, 0, 3);
    give(v, book, 1);
    give(v, book, 0, 2);
    CHECK(hashOf(u) == hashOf(v));

    CHECK(take(u, book, 0, 4) == 4 && total(u, kSpeed) == 1060 && take(u, book, 0, 0xFFFFFFFFu) == 1 && take(u, book, 0) == 0 && total(u, kSpeed) == 960);
    CHECK(give(u, book, kNone) == 0 && give(u, book, 3) == 0 && take(u, book, 3) == 0 && give(u, book, 0, 0) == 0 && take(u, book, 1, 0) == 0);
    give(u, book, 2, 99); // below nothing is nothing, and there is a most
    CHECK(total(u, kSpeed) == 0 && total(u, kDamage) == 991000);

    // A changed book: new numbers, fewer stacks, and what is gone counts no more
    book.upgrade[1].change[kDamageTaken] = -200;
    book.upgrade[2].maxStacks = 1;
    refresh(u, book);
    CHECK(total(u, kDamageTaken) == 800 && stacksOf(u, 2) == 1 && total(u, kDamage) == 11000);
    book.count = 2;
    refresh(u, book);
    CHECK(stacksOf(u, 2) == 0 && total(u, kDamage) == 1000 && total(u, kSpeed) == 960);
    clear(u);
    CHECK(stacksOf(u, 1) == 0 && total(u, kSpeed) == 1000 && u.round == 0);
}

// What is given or taken while cards are shown: the ones that became impossible go, and a press meant for the old cards does nothing
static void openOfferFollows() {
    UpgradeTable t;
    add(t, "a");
    add(t, "b").needs = "base";
    add(t, "base");
    const Book book = bookOf(t);
    Upgrades u;
    give(u, book, 2);
    offer(u, book, Tuning{}, 1, 0);
    CHECK(u.choices == 2 && shows(u, 0) && shows(u, 1));
    const UpgradePress early = pressed(u, PressKind::Pick, 1);
    CHECK(isFor(early, u));
    give(u, book, 0);
    CHECK(u.choices == 1 && u.choice[0] == 1 && !isFor(early, u) && isFor(pressed(u, PressKind::Pick), u));
    take(u, book, 2);
    CHECK(!isOpen(u) && u.rerolls == 0 && !isFor(pressed(u, PressKind::Pick), u)); // nothing left to show: closed
}

static void sameEverywhere() {
    UpgradeTable t;
    for (u32 i = 0; i < 20; ++i) add(t, ("u" + std::to_string(i)).c_str(), 3).rarity = static_cast<Rarity>(i % 4);
    for (u32 i = 0; i < 20; ++i) t[i].damage = static_cast<f32>(i);
    const Book book = bookOf(t);
    Tuning tuning;
    tuning.pickTime.value = 7;
    const auto play = [&](Upgrades& u, u32 from, u32 to) {
        for (u32 tick = from; tick < to; ++tick) {
            step(u, book, tick);
            if (tick % 5 == 0) offer(u, book, tuning, 0, tick);
            if (tick % 11 == 0) reroll(u, book, tuning);
            if (tick % 8 == 3) pick(u, book, tick % 3);
        }
    };
    Upgrades a, b;
    seed(a, 5, 1);
    seed(b, 5, 1);
    play(a, 0, 300);
    play(b, 0, 150);
    const Upgrades snapshot = b; // rewind and late join copy the state
    play(b, 150, 300);
    CHECK(hashOf(a) == hashOf(b) && total(a, kDamage) > 2000);
    b = snapshot;
    CHECK(hashOf(a) != hashOf(b));
    play(b, 150, 300);
    CHECK(hashOf(a) == hashOf(b));
}

struct Id {
    u32 slot, generation;
};

// The system as a game runs it: upgrades from files, flow rows as in docs/index.md, outputs for movement and health
static void composed() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "mealkit_upgrades_tests";
    fs::remove_all(dir);
    fs::create_directories(dir / "assets/upgrades");
    const auto write = [&](const char* name, const char* text) { std::ofstream(dir / "assets/upgrades" / name, std::ios::binary) << text; };
    write("a.upgrades", "@format upgrades 1\n\nupgrade boots\n  title Swift boots\n  maxStacks 3\n  speed 10\n\nupgrade plates\n  maxStacks 2\n  damageTaken -20\n  maxHealth 50\n");
    write("b.upgrades", "@format upgrades 1\nupgrade blade\n  rarity Rare\n  damage 25\nupgrade champion\n  onlyGiven true\n  speed 100\n");
    const std::string before = mealkit::projectRoot();
    mealkit::setProjectRoot(dir.string());

    const char* text = "@format compose 1\nkind Pawn\n  use upgrades\n    maxHealth 200\n    pickTime 1\n    rerolls 0\norder\n  upgrades\n  flow\n";
    sys::Composition composition;
    std::vector<std::string> errors;
    CHECK(sys::parseComposition(text, "game.compose", composition, errors));
    sys::Runner runner;
    sys::ComponentStore parts;
    CHECK(runner.setup(composition, {"Pawn"}, parts, errors));
    const Files* files = runner.fileData<Files>("upgrades");
    CHECK(files && files->book.count == 4 && files->table.ids[2] == "blade" && files->table[0].title == "Swift boots");

    mealkit::sim::Table<sys::FlowRow> flow;
    const auto row = [&](const char* when, const char* from, const char* run, const char* with, f32 amount) {
        flow.ids.push_back("r" + std::to_string(flow.ids.size()));
        flow.rows.emplace_back();
        sys::FlowRow& r = flow.rows.back();
        r.when = when, r.from = from, r.run = run, r.with = with, r.amount = amount;
    };
    row("upgrades.picked", "blade", "upgrades.give", "champion", 1); // a set bonus
    row("upgrades.skipped", "", "upgrades.give", "boots", 1);        // a consolation
    CHECK(runner.setFlow(flow, errors));
    for (const std::string& e : errors) std::printf("%s\n", e.c_str());

    const u32 rate = mealkit::reflect::tickRate();
    const auto act = [&](u32 slot, const char* action, f32 amount, u32 tick, const char* with = nullptr) {
        return runner.act(parts, "Pawn", Id{slot, 1}, "upgrades", action, amount, tick, with);
    };
    const auto value = [&](u32 slot, const char* output) { return parts.value("Pawn", slot, output, -1.0f); };
    runner.place(parts, "Pawn", 0, 0);
    runner.place(parts, "Pawn", 1, 500); // attached late
    const Owner* one = ownerOf(parts, "Pawn", 0);
    const Owner* two = ownerOf(parts, "Pawn", 1);
    CHECK(one && two && !ownerOf(parts, "Pawn", 2) && value(0, "speed") == 1.0f && value(1, "maxHealth") == 200.0f && value(0, "damage") == 1.0f);
    CHECK(seed(parts, "Pawn", 0, 42, 0) && !seed(parts, "Pawn", 7, 42, 0) && !seed(parts, "Crate", 0, 42, 0) && one->upgrades.seeded);

    // give and take, by name. Amounts that are no whole number of stacks do nothing or are rounded down
    CHECK(act(0, "give", 2.9f, 1, "boots") && stacksOf(one->upgrades, 0) == 2 && value(0, "speed") == 1.2f && value(1, "speed") == 1.0f);
    for (const f32 amount : {0.0f, -1.0f, 0.99f, kNan, -kInf}) CHECK(!act(0, "give", amount, 1, "boots") && !act(0, "take", amount, 1, "boots"));
    CHECK(!act(0, "give", 1, 1, "nobody") && !act(0, "give", 1, 1, nullptr) && !act(0, "take", 1, 1, "plates"));
    CHECK(act(0, "give", kInf, 1, "boots") && stacksOf(one->upgrades, 0) == 3 && !act(0, "give", 1, 1, "boots"));
    CHECK(act(0, "take", 1e30f, 1, "boots") && value(0, "speed") == 1.0f);
    CHECK(act(0, "give", 1, 1, "plates") && value(0, "maxHealth") == 300.0f && value(0, "damageTaken") == 0.8f);
    CHECK(runner.events().empty()); // the row that gave it knows

    // offer: the round, or 0 to count by itself
    for (const f32 amount : {-1.0f, kNan, -kInf}) CHECK(!act(0, "offer", amount, 2));
    CHECK(act(0, "offer", 0, 2) && one->upgrades.round == 1 && one->upgrades.choices == 3 && !act(0, "offer", 0, 2));
    CHECK(runner.events().size() == 1 && runner.events()[0].event.event == 0 && runner.events()[0].event.slot == 0);
    for (const f32 amount : {0.0f, 4.0f, -1.0f, kNan, kInf, 1e30f}) CHECK(!act(0, "pick", amount, 2));
    CHECK(!act(0, "reroll", 1, 2) && isOpen(one->upgrades)); // none in the settings

    // A press goes through the game's commands: only for the cards it was meant for
    u32 blade = 0;
    while (one->upgrades.choice[blade] != 2) ++blade;
    UpgradePress in = pressed(one->upgrades, PressKind::Pick, blade);
    UpgradePress stale = in, broken = in, beyond = in;
    --stale.offer;
    broken.kind = static_cast<PressKind>(77);
    beyond.choice = 0xFFFFFFFFu;
    CHECK(!press(runner, parts, "Pawn", Id{0, 1}, stale, 3) && !press(runner, parts, "Pawn", Id{0, 1}, broken, 3) && !press(runner, parts, "Pawn", Id{0, 1}, beyond, 3));
    CHECK(!press(runner, parts, "Pawn", Id{1, 1}, in, 3) && !press(runner, parts, "Pawn", Id{9, 1}, in, 3));
    runner.clearEvents();
    CHECK(press(runner, parts, "Pawn", Id{0, 1}, in, 3) && !press(runner, parts, "Pawn", Id{0, 1}, in, 3) && value(0, "damage") == 1.25f);
    CHECK(runner.events().size() == 1 && runner.events()[0].event.event == 1 && runner.events()[0].event.value == 1.0f);
    CHECK(runner.events()[0].event.name == files->table.ids[2].c_str()); // in the files, not a copy
    runner.step(parts, 3); // the row about the blade gives the mark that is never offered
    CHECK(stacksOf(one->upgrades, 3) == 1 && value(0, "speed") == 2.0f);

    // The time runs out: the first card is taken, at that tick, and reported with its stacks
    runner.clearEvents();
    CHECK(act(1, "offer", 5, 10) && two->upgrades.round == 5 && two->upgrades.seeded);
    const u32 first = two->upgrades.choice[0];
    runner.step(parts, 10 + rate - 1);
    CHECK(isOpen(two->upgrades) && runner.events().size() == 1);
    runner.step(parts, 10 + rate);
    CHECK(!isOpen(two->upgrades) && stacksOf(two->upgrades, first) == 1 && runner.events().size() == 2 && runner.events()[1].event.name == files->table.ids[first]);

    // Skipping, and an offer that closes because its last card was given away
    act(1, "clear", 1, 100);
    runner.clearEvents();
    CHECK(act(1, "offer", 0, 100) && act(1, "skip", 1, 100) && !act(1, "skip", 1, 100) && runner.events().back().event.event == 2);
    runner.step(parts, 101);
    CHECK(stacksOf(two->upgrades, 0) == 1);
    act(1, "give", 9, 102, "boots");
    act(1, "give", 9, 102, "plates");
    CHECK(act(1, "offer", 0, 102) && two->upgrades.choices == 1);
    runner.clearEvents();
    CHECK(act(1, "give", 1, 102, "blade") && !isOpen(two->upgrades) && runner.events().size() == 1 && runner.events()[0].event.event == 2);
    runner.clearEvents();
    CHECK(!act(1, "offer", 0, 102) && !isOpen(two->upgrades) && runner.events().size() == 1 && runner.events()[0].event.event == 3); // nothing left
    CHECK(act(1, "clear", 1, 103) && value(1, "speed") == 1.0f && value(1, "maxHealth") == 200.0f);

    // Files saved during solo play: new numbers count at once and keep the upgrades
    write("a.upgrades", "@format upgrades 1\nupgrade boots\n  maxStacks 3\n  speed 10\nupgrade plates\n  maxStacks 2\n  damageTaken -50\n");
    CHECK(runner.reload(composition, flow, parts, 104, errors));
    one = ownerOf(parts, "Pawn", 0);
    runner.step(parts, 105);
    CHECK(value(0, "damageTaken") == 0.5f && value(0, "maxHealth") == 200.0f && value(0, "damage") == 1.25f);
    // One more upgrade in front: the numbers mean others now, so everyone starts over and an open offer is reported as closed
    act(0, "offer", 0, 105);
    CHECK(isOpen(one->upgrades));
    write("a.upgrades", "@format upgrades 1\nupgrade new\nupgrade boots\nupgrade plates\n");
    CHECK(runner.reload(composition, flow, parts, 106, errors));
    one = ownerOf(parts, "Pawn", 0);
    runner.clearEvents();
    runner.step(parts, 107);
    CHECK(!isOpen(one->upgrades) && value(0, "damage") == 1.0f && runner.events().size() == 1 && runner.events()[0].event.event == 2);
    CHECK(act(0, "give", 1, 107, "blade")); // starting over happens once
    runner.step(parts, 108);
    CHECK(value(0, "damage") == 1.25f);

    // Upgrades that take all health away leave one point
    write("a.upgrades", "@format upgrades 1\nupgrade new\n  maxHealth -100\nupgrade boots\nupgrade plates\n");
    CHECK(runner.reload(composition, flow, parts, 109, errors) && act(0, "give", 1, 109, "new") && value(0, "maxHealth") == 1.0f);

    // What is wrong is named by file and line, and nothing is attached
    write("a.upgrades", "@format upgrades 1\nupgrade boots\n  maxStacks 0\n  sped 3\nupgrade blade\nupgrade two words\n");
    sys::Runner bad;
    sys::ComponentStore none;
    errors.clear();
    CHECK(!bad.setup(composition, {"Pawn"}, none, errors) && errors.size() == 4);
    CHECK(mentions(errors, "upgrades/a.upgrades(2): boots: unknown field 'sped'; did you mean 'speed'?"));
    CHECK(mentions(errors, "upgrades/a.upgrades(2): boots: maxStacks must be 1 to 99"));
    CHECK(mentions(errors, "upgrades/a.upgrades(6): 'two words': an upgrade's name is one word"));
    CHECK(mentions(errors, "upgrades/b.upgrades(2): another file has an upgrade 'blade' too"));
    CHECK(!bad.fileData<Files>("upgrades"));

    // No files at all: a match without upgrades
    fs::remove_all(dir / "assets/upgrades");
    sys::Runner bare;
    sys::ComponentStore store;
    errors.clear();
    CHECK(bare.setup(composition, {"Pawn"}, store, errors));
    bare.place(store, "Pawn", 0, 0);
    CHECK(!bare.act(store, "Pawn", Id{0, 1}, "upgrades", "offer", 0.0f, 1, nullptr) && store.value("Pawn", 0, "speed", -1.0f) == 1.0f);

    mealkit::setProjectRoot(before);
    fs::remove_all(dir);
}

// A system that slows and toughens, in the place of effects
MEALKIT_STRUCT(Slowed) { MEALKIT_FIELD(f32, speed, 0.5f, "Speed"); };
static void stepSlowed(sys::Context&, sys::Components<Slowed>) {}
static f32 slowedOutput(const Slowed& s, u32 index) { return index == 0 ? s.speed : 80.0f; }
MEALKIT_SYSTEM(slowed, "slowed") {
    system.component<Slowed>();
    system.outputs = {"speed", "maxHealth"};
    system.onStep<Slowed, &stepSlowed>();
    system.onOutput<Slowed, &slowedOutput>();
}

// Next to another system with the same outputs: the first in the file counts, and a wire puts one on top of the other
static void together() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "mealkit_upgrades_tests_together";
    fs::remove_all(dir);
    fs::create_directories(dir / "assets/upgrades");
    std::ofstream(dir / "assets/upgrades/a.upgrades", std::ios::binary) << "@format upgrades 1\nupgrade boots\n  maxStacks 2\n  speed 50\n  maxHealth 25\n";
    const std::string before = mealkit::projectRoot();
    mealkit::setProjectRoot(dir.string());
    const auto run = [&](const char* text, f32 slowed, f32& speed, f32& health) {
        sys::Composition composition;
        std::vector<std::string> errors;
        CHECK(sys::parseComposition(text, "game.compose", composition, errors));
        sys::Runner runner;
        sys::ComponentStore parts;
        CHECK(runner.setup(composition, {"Pawn"}, parts, errors));
        for (const std::string& e : errors) std::printf("%s\n", e.c_str());
        runner.place(parts, "Pawn", 0, 0);
        parts.edit<Slowed>("Pawn", 0, "slowed")->speed = slowed;
        runner.act(parts, "Pawn", Id{0, 1}, "upgrades", "give", 1.0f, 1, "boots");
        runner.step(parts, 1);
        speed = parts.value("Pawn", 0, "speed", -1.0f);
        health = parts.value("Pawn", 0, "maxHealth", -1.0f);
    };
    f32 speed = 0, health = 0;
    run("@format compose 1\nkind Pawn\n  use slowed\n  use upgrades\norder\n  slowed\n  upgrades\n", 0.5f, speed, health);
    CHECK(speed == 0.5f && health == 80.0f); // the upgrade is not in it
    run("@format compose 1\nkind Pawn\n  use upgrades\n  use slowed\norder\n  slowed\n  upgrades\n", 0.5f, speed, health);
    CHECK(speed == 1.5f && health == 125.0f); // now the slow isn't
    const char* wired = "@format compose 1\nkind Pawn\n  use upgrades\n    speed @slowed.speed\n    maxHealth @slowed.maxHealth\n  use slowed\norder\n  slowed\n  upgrades\n";
    run(wired, 0.5f, speed, health);
    CHECK(speed == 0.75f && health == 100.0f); // both
    for (const f32 broken : {kNan, -3.0f, -kInf}) {
        run(wired, broken, speed, health);
        CHECK(speed == 0.0f && health == 100.0f);
    }
    run(wired, kInf, speed, health);
    CHECK(speed == 2000000.0f);

    // Wires taken off during solo play leave nothing behind
    sys::Composition with, without;
    std::vector<std::string> errors;
    CHECK(sys::parseComposition(wired, "game.compose", with, errors));
    CHECK(sys::parseComposition("@format compose 1\nkind Pawn\n  use upgrades\n  use slowed\norder\n  slowed\n  upgrades\n", "game.compose", without, errors));
    sys::Runner runner;
    sys::ComponentStore parts;
    CHECK(runner.setup(with, {"Pawn"}, parts, errors));
    runner.place(parts, "Pawn", 0, 0);
    runner.step(parts, 1);
    CHECK(parts.value("Pawn", 0, "speed", -1.0f) == 0.5f && parts.value("Pawn", 0, "maxHealth", -1.0f) == 80.0f);
    CHECK(runner.reload(without, mealkit::sim::Table<sys::FlowRow>{}, parts, 2, errors));
    runner.step(parts, 2);
    CHECK(parts.value("Pawn", 0, "speed", -1.0f) == 1.0f && parts.value("Pawn", 0, "maxHealth", -1.0f) == 100.0f);
    mealkit::setProjectRoot(before);
    fs::remove_all(dir);
}

// A match system in the place of matchflow: its rounds end on ticks 10, 20 and 30
MEALKIT_STRUCT(Rounds) { MEALKIT_FIELD(u32, ended, 0, "Rounds"); };
static void stepRounds(sys::Context& c, sys::Components<Rounds> all) {
    all.forEach([&](Rounds& r, u32 slot) {
        if (c.tick % 10 != 0 || c.tick > 30) return;
        ++r.ended;
        c.emit(2, slot);
    });
}
MEALKIT_SYSTEM(matchflow, "matchflow") {
    system.match = true;
    system.component<Rounds>();
    system.events = {"countdownStart", "roundStart", "roundEnd", "matchEnd"};
    system.onStep<Rounds, &stepRounds>();
}

// The composition, flow rows and example file of docs/index.md, as they stand there
static void docsExample(const std::string& moduleFolder) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "mealkit_upgrades_tests_docs";
    fs::remove_all(dir);
    fs::create_directories(dir / "assets/upgrades");
    fs::copy_file(moduleFolder + "/docs/examples/run.upgrades", dir / "assets/upgrades/run.upgrades");
    const std::string before = mealkit::projectRoot();
    mealkit::setProjectRoot(dir.string());
    std::string docs = readAll(moduleFolder + "/docs/index.md");
    std::erase(docs, '\r');
    const auto block = [&](const char* start) { // the code block that begins with this line
        const size_t at = docs.find(std::string("```\n") + start + "\n");
        CHECK(at != std::string::npos);
        return at == std::string::npos ? std::string() : docs.substr(at + 4, docs.find("```", at + 4) - at - 4);
    };

    mealkit::sim::Table<sys::FlowRow> flow;
    std::istringstream lines(block("row round_over"));
    std::vector<std::pair<std::string, std::string>> fields;
    std::string warnings;
    const auto finish = [&] {
        if (!fields.empty()) mealkit::reflect::fromText(mealkit::reflect::typeOf<sys::FlowRow>(), &flow.rows.back(), fields, &warnings);
        fields.clear();
    };
    for (std::string line; std::getline(lines, line);) {
        const size_t space = line.find(' ');
        if (space == std::string::npos) continue;
        const std::string key = line.substr(0, space), text = line.substr(space + 1);
        if (key == "row") {
            finish();
            flow.ids.push_back(text);
            flow.rows.emplace_back();
        } else {
            fields.emplace_back(key, text);
        }
    }
    finish();
    CHECK(flow.size() == 3 && warnings.empty());

    sys::Composition composition;
    std::vector<std::string> errors;
    const std::string text = "@format compose 1\nkind Match\n  use matchflow\n" + block("kind Pawn\n  use upgrades\n    pickTime 20") + "order\n  matchflow\n  upgrades\n  flow\n";
    CHECK(sys::parseComposition(text, "game.compose", composition, errors));
    sys::Runner runner;
    sys::ComponentStore parts;
    CHECK(runner.setup(composition, {"Pawn"}, parts, errors) && runner.setFlow(flow, errors));
    for (const std::string& e : errors) std::printf("%s\n", e.c_str());
    const u32 slots[2] = {0, 3};
    const mealkit::Vec3 points[2] = {};
    for (const u32 slot : slots) runner.place(parts, "Pawn", slot, 0);
    const Files* files = runner.fileData<Files>("upgrades");
    const u32 twin = files->table.find("twin_blades"), sharp = files->table.find("sharp_blade"), boots = files->table.find("swift_boots"), champion = files->table.find("champion");
    const auto have = [&](u32 slot) -> const Upgrades& { return ownerOf(parts, "Pawn", slot)->upgrades; };
    for (u32 tick = 1; tick <= 10; ++tick) {
        runner.setVisitors("Pawn", slots, points, 2);
        runner.step(parts, tick);
        runner.clearEvents(); // as a game does at the start of a tick
    }
    CHECK(isOpen(have(0)) && isOpen(have(3)) && have(0).round == 1 && have(3).choices == 3 && have(0).deadline.readyTick == 10 + 20 * mealkit::reflect::tickRate());
    const u32 bootsBefore = stacksOf(have(3), boots);
    CHECK(runner.act(parts, "Pawn", Id{3, 1}, "upgrades", "skip", 1.0f, 11) && runner.act(parts, "Pawn", Id{0, 1}, "upgrades", "give", 1.0f, 11, "sharp_blade"));
    CHECK(runner.act(parts, "Pawn", Id{0, 1}, "upgrades", "skip", 1.0f, 11));
    runner.step(parts, 11);
    runner.clearEvents(); // as a game does at the start of a tick
    CHECK(stacksOf(have(3), boots) == bootsBefore + 1 && !isOpen(have(3)));
    // Twin blades is one of the cards sooner or later; whoever takes it gets the mark
    u32 tick = 40;
    for (bool found = false; !found && tick < 400; ++tick) {
        runner.act(parts, "Pawn", Id{0, 1}, "upgrades", "offer", 0.0f, tick);
        for (u32 c = 0; c < have(0).choices; ++c)
            if (have(0).choice[c] == twin) found = runner.act(parts, "Pawn", Id{0, 1}, "upgrades", "pick", static_cast<f32>(c + 1), tick);
        if (!found) runner.act(parts, "Pawn", Id{0, 1}, "upgrades", "skip", 1.0f, tick);
        runner.step(parts, tick);
        runner.clearEvents(); // as a game does at the start of a tick
    }
    CHECK(stacksOf(have(0), twin) == 1 && stacksOf(have(0), sharp) == 1 && stacksOf(have(0), champion) == 1);
    CHECK(parts.value("Pawn", 0, "damage", -1.0f) == 1.8f); // 15 + 40 + 25 percent
    mealkit::setProjectRoot(before);
    fs::remove_all(dir);
}

struct FakeAction {
    std::string name;
    mealkit::i32 listIndex = -1;
};

static void cards(const std::string& moduleFolder) {
    // The example file of the docs reads without a word and works
    std::vector<mealkit::text::Block> blocks;
    std::vector<std::string> errors;
    CHECK(mealkit::text::readBlocks(readAll(moduleFolder + "/docs/examples/run.upgrades"), {"upgrades", 1}, "run.upgrades", "upgrade", blocks, errors));
    UpgradeTable t;
    std::string warnings;
    for (const mealkit::text::Block& b : blocks) {
        t.ids.push_back(b.name);
        t.rows.emplace_back();
        mealkit::reflect::fromText(mealkit::reflect::typeOf<UpgradeRow>(), &t.rows.back(), b.fields, &warnings);
    }
    if (!warnings.empty()) std::printf("run.upgrades: %s\n", warnings.c_str());
    CHECK(warnings.empty() && errors.empty() && t.size() == 8);
    const Book book = bookOf(t);
    CHECK(book.upgrade[t.find("glass_cannon")].change[kDamage] == 1000 && book.upgrade[t.find("champion")].onlyGiven);

    Tuning tuning;
    tuning.pickTime.value = 61;
    FakeStrings strings;
    strings.lines["Swift boots"] = "Translated";
    strings.lines["upgrades.common"] = "Common!";
    t[2].title.clear();
    t[1].icon = "ui/icons/skin.png";
    UpgradesVm vm;
    Upgrades u;
    fill(vm, u, book, t, 0, strings);
    CHECK(!vm.open && vm.cardsCount == 0 && !vm.timed && vm.seconds == 0 && !vm.canReroll);
    give(u, book, 0, 2);
    offer(u, book, tuning, 1, 0);
    u.choice = {0, 1, 2, 0};
    CHECK(u.choices == 3);
    mealkit::reflect::setTickRate(30);
    fill(vm, u, book, t, 0, strings);
    CHECK(vm.open && vm.cardsCount == 3 && vm.round == 1 && vm.timed && vm.seconds == 3 && vm.rerolls == 1 && vm.canReroll);
    CHECK(vm.cards[0].title == "Translated" && vm.cards[0].stacks == "2 / 5" && vm.cards[0].stackable && vm.cards[0].key == "1" && !vm.cards[0].hasIcon);
    CHECK(vm.cards[0].rarityText == "Common!" && vm.cards[0].about == "You move 10% faster.");
    CHECK(vm.cards[1].icon == "ui/icons/skin.png" && vm.cards[1].hasIcon && vm.cards[1].stacks == "0 / 5" && vm.cards[2].title == "sharp_blade" && vm.cards[2].key == "3");
    fill(vm, u, book, t, 1, strings);
    CHECK(vm.seconds == 2);
    fill(vm, u, book, t, 60, strings);
    CHECK(vm.seconds == 1);
    u.choice = {t.find("iron_plates") == 3 ? u8{3} : u8{0}, 6, 0, 0};
    u.choices = 2;
    fill(vm, u, book, t, 61, strings);
    CHECK(vm.seconds == 0 && vm.cards[0].rarity == Rarity::Rare && vm.cards[0].rarityText == "upgrades.rare" && !vm.cards[1].stackable && vm.cards[1].rarity == Rarity::Legendary);

    // Buttons to commands
    using Actions = std::vector<FakeAction>;
    CHECK(!press(u, Actions{}) && !press(u, Actions{{"menu.quit", 0}, {"upgrades.pick", -1}}));
    const auto card = press(u, Actions{{"menu.quit", 0}, {"upgrades.pick", 1}});
    CHECK(card && card->kind == PressKind::Pick && card->choice == 1 && card->offer == u.offer);
    CHECK(press(u, Actions{{"upgrades.reroll"}})->kind == PressKind::Reroll && press(u, Actions{{"upgrades.skip"}})->kind == PressKind::Skip);
    skip(u);
    CHECK(!press(u, Actions{{"upgrades.skip"}}));

    // Both languages have every word the screen and the cards use
    const std::string ui = readAll(moduleFolder + "/assets/ui/upgrade_offer.ui");
    for (const char* language : {"en", "ko"}) {
        const std::string lines = readAll(moduleFolder + "/assets/strings/" + language + ".txt");
        for (u32 r = 0; r < kRarities; ++r) CHECK(lines.find(std::string("\n") + rarityKey(static_cast<Rarity>(r)) + " = ") != std::string::npos);
        u32 keys = 0;
        for (size_t at = ui.find(" key upgrades."); at != std::string::npos; at = ui.find(" key upgrades.", at + 1)) {
            const std::string key = ui.substr(at + 5, ui.find_first_of("\r\n", at) - at - 5);
            CHECK(lines.find("\n" + key + " = ") != std::string::npos);
            ++keys;
        }
        CHECK(keys == 4);
    }
}

int main() {
    loading();
    offers();
    weights();
    rerolls();
    timeLimit();
    totals();
    openOfferFollows();
    sameEverywhere();
    composed();
    together();
    docsExample(UPGRADES_MODULE_DIR);
    cards(UPGRADES_MODULE_DIR);
    if (g_failed) {
        std::printf("%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("upgrades tests passed\n");
    return 0;
}
