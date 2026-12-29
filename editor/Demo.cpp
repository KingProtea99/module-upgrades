// Offers of a run, round after round: pick a card and watch what it adds up to.
#include "upgrades/sim/Upgrades.h"
#include "upgrades/view/UpgradesView.h"

#include "mealkit/editor/ModuleDemo.h"

namespace {

using mealkit::u32;
using namespace upgrades;

struct NoStrings {
    bool has(const std::string& key) const { return key.rfind("upgrades.", 0) == 0; }
    std::string_view get(const std::string& key) const { // the module's own words, as in assets/strings/en.txt
        return key == "upgrades.rare" ? "Rare" : key == "upgrades.epic" ? "Epic" : key == "upgrades.legendary" ? "Legendary" : "Common";
    }
};

mealkit::sim::Table<UpgradeRow> demoUpgrades() {
    mealkit::sim::Table<UpgradeRow> t;
    const auto add = [&](const char* id, const char* title, const char* about, Rarity rarity, u32 maxStacks) -> UpgradeRow& {
        t.ids.push_back(id);
        t.rows.emplace_back();
        UpgradeRow& row = t.rows.back();
        row.title = title;
        row.about = about;
        row.rarity = rarity;
        row.maxStacks = maxStacks;
        return row;
    };
    add("swift_boots", "Swift boots", "10% faster", Rarity::Common, 5).speed = 10.0f;
    add("thick_skin", "Thick skin", "20% more health", Rarity::Common, 5).maxHealth = 20.0f;
    add("sharp_blade", "Sharp blade", "15% more damage", Rarity::Common, 5).damage = 15.0f;
    UpgradeRow& plates = add("iron_plates", "Iron plates", "12% less damage taken, 4% slower", Rarity::Rare, 3);
    plates.damageTaken = -12.0f;
    plates.speed = -4.0f;
    UpgradeRow& twin = add("twin_blades", "Twin blades", "40% more damage. Needs Sharp blade", Rarity::Epic, 1);
    twin.needs = "sharp_blade";
    twin.damage = 40.0f;
    UpgradeRow& glass = add("glass_cannon", "Glass cannon", "Twice the damage, half as much more taken. Not with Iron plates", Rarity::Epic, 1);
    glass.excludes = "iron_plates";
    glass.firstRound = 3;
    glass.damage = 100.0f;
    glass.damageTaken = 50.0f;
    UpgradeRow& heart = add("second_heart", "Second heart", "Twice the health", Rarity::Legendary, 1);
    heart.firstRound = 4;
    heart.maxHealth = 100.0f;
    return t;
}

ImU32 rarityColor(Rarity rarity) {
    static constexpr ImU32 kColors[kRarities] = {IM_COL32(154, 164, 178, 255), IM_COL32(79, 163, 255, 255), IM_COL32(182, 120, 255, 255), IM_COL32(255, 179, 71, 255)};
    return kColors[static_cast<u32>(rarity)];
}

// true when it was pressed
bool drawCard(const CardVm& card, float width, float height) {
    ImGui::PushID(card.key.c_str());
    const bool clicked = ImGui::InvisibleButton("##card", ImVec2(width, height));
    const bool over = ImGui::IsItemHovered();
    ImGui::PopID();
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float pad = ImGui::GetFontSize() * 0.75f, line = ImGui::GetTextLineHeightWithSpacing();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(a, b, ImGui::GetColorU32(over ? mkkit::gray(5) : mkkit::gray(3)), 8.0f);
    draw->AddRect(a, b, rarityColor(card.rarity), 8.0f, 0, over ? 2.5f : 1.5f);
    draw->PushClipRect(a, b, true);
    draw->AddText(ImVec2(a.x + pad, a.y + pad), rarityColor(card.rarity), card.rarityText.c_str());
    if (card.stackable) draw->AddText(ImVec2(b.x - pad - ImGui::CalcTextSize(card.stacks.c_str()).x, a.y + pad), ImGui::GetColorU32(ImGuiCol_TextDisabled), card.stacks.c_str());
    draw->AddText(nullptr, ImGui::GetFontSize() * 1.2f, ImVec2(a.x + pad, a.y + pad + line * 1.3f), ImGui::GetColorU32(ImGuiCol_Text), card.title.c_str());
    draw->AddText(nullptr, 0.0f, ImVec2(a.x + pad, a.y + pad + line * 2.8f), ImGui::GetColorU32(ImGuiCol_Text, 0.75f), card.about.c_str(), nullptr, width - pad * 2.0f);
    const float cap = ImGui::GetFontSize() * 1.6f;
    const ImVec2 at((a.x + b.x - cap) * 0.5f, b.y - pad - cap), word = ImGui::CalcTextSize(card.key.c_str());
    draw->AddRectFilled(at, ImVec2(at.x + cap, at.y + cap), ImGui::GetColorU32(mkkit::gray(6)), 4.0f);
    draw->AddText(ImVec2(at.x + (cap - word.x) * 0.5f, at.y + (cap - word.y) * 0.5f), ImGui::GetColorU32(ImGuiCol_Text), card.key.c_str());
    draw->PopClipRect();
    return clicked;
}

} // namespace

MEALKIT_MODULE_DEMO(upgrades_demo, "upgrades", "Pick one of three cards, round after round") {
    static mealkit::editor::ModuleDemo demo = mealkit::editor::ModuleDemo::atGameRate();
    static mealkit::sim::Table<UpgradeRow> table;
    static Book book;
    static Upgrades mine;
    static Tuning tuning;
    static int choices = 3, rerolls = 2, legendary = 5, match = 1;
    static float pickSeconds = 12.0f;
    static UpgradesVm vm;

    tuning.choices = static_cast<u32>(choices);
    tuning.rerolls = static_cast<u32>(rerolls);
    tuning.legendary = static_cast<u32>(legendary);
    tuning.pickTime = mealkit::Ticks::seconds(pickSeconds);
    const auto ask = [&] {
        switch (offer(mine, book, tuning, 0, demo.tick())) {
        case Offered::Opened: demo.event("round %u: %u cards offered", mine.round, mine.choices); break;
        case Offered::Nothing: demo.event("round %u: nothing left to offer", mine.round); break;
        case Offered::Refused: demo.event("refused: an offer is open"); break;
        }
    };
    const auto tell = [&](u32 upgrade, const char* how) {
        if (upgrade != kNone) demo.event("%s: %s, now %u", how, table[upgrade].title.c_str(), stacksOf(mine, upgrade));
    };

    const u32 steps = demo.begin(window, "Offers a player a few upgrades and adds up what they take. Rare ones come less often, and some need or rule out another.");
    if (demo.restarted()) {
        table = demoUpgrades();
        std::vector<std::string> errors;
        compile(table, book, errors);
        mine = {};
        seed(mine, static_cast<mealkit::u64>(match), 0);
        ask();
    }
    for (u32 i = 0; i < steps; ++i) tell(step(mine, book, demo.nextTick()), "time is up");
    fill(vm, mine, book, table, demo.tick(), NoStrings{});

    demo.beginMain();
    char words[96];
    if (!vm.open) std::snprintf(words, sizeof(words), "Round %u is over", vm.round);
    else if (vm.timed) std::snprintf(words, sizeof(words), "Round %u: choose an upgrade, %u s left", vm.round, vm.seconds);
    else std::snprintf(words, sizeof(words), "Round %u: choose an upgrade", vm.round);
    demo.section(words);
    const float gap = ImGui::GetStyle().ItemSpacing.x, height = ImGui::GetFontSize() * 11.0f;
    const float width = (ImGui::GetContentRegionAvail().x - gap * static_cast<float>(kMaxChoices - 1)) / static_cast<float>(choices > 3 ? 4 : 3);
    if (vm.open) {
        for (u32 c = 0; c < vm.cardsCount; ++c) {
            if (c) ImGui::SameLine();
            if (drawCard(vm.cards[c], width, height)) tell(pick(mine, book, c), "picked");
        }
    } else if (ImGui::BeginChild("##closed", ImVec2(-FLT_MIN, height), ImGuiChildFlags_Borders)) {
        ImGui::TextDisabled("No offer is open. Start the next round.");
        ImGui::EndChild();
    } else {
        ImGui::EndChild();
    }
    demo.section("What it adds up to");
    static constexpr const char* kNames[kStats] = {"speed", "maxHealth", "damageTaken", "damage"};
    for (u32 s = 0; s < kStats; ++s) {
        if (s == kMaxHealth) std::snprintf(words, sizeof(words), "%s  %.0f", kNames[s], static_cast<double>(tuning.maxHealth * multiplier(mine, s)));
        else std::snprintf(words, sizeof(words), "%s  x %.2f", kNames[s], static_cast<double>(multiplier(mine, s)));
        demo.bar(multiplier(mine, s) / 3.0f, words);
    }
    demo.endMain();

    demo.beginSide();
    demo.section("Do something");
    if (demo.button("Next round", -FLT_MIN)) ask();
    std::snprintf(words, sizeof(words), "Reroll (%u left)###reroll", vm.rerolls);
    if (demo.button(words, -FLT_MIN)) demo.event(reroll(mine, book, tuning) ? "rerolled" : "no reroll: none left, or no other card");
    if (demo.button("Skip", -FLT_MIN) && skip(mine)) demo.event("skipped");
    demo.section("The player has");
    if (ImGui::BeginChild("##owned", ImVec2(0.0f, ImGui::GetTextLineHeightWithSpacing() * 7.3f))) {
        for (u32 i = 0; i < book.count; ++i)
            if (mine.stacks[i]) ImGui::Text("%s  %u / %u", table[i].title.c_str(), stacksOf(mine, i), book.upgrade[i].maxStacks);
            else ImGui::TextDisabled("%s", table[i].title.c_str());
    }
    ImGui::EndChild();
    demo.section("Settings (from the next offer on)");
    ImGui::PushItemWidth(-FLT_MIN);
    ImGui::SliderInt("##choices", &choices, 1, static_cast<int>(kMaxChoices), "%d cards");
    ImGui::SliderInt("##rerolls", &rerolls, 0, 5, "%d rerolls");
    ImGui::SliderFloat("##time", &pickSeconds, 0.0f, 30.0f, "%.0f s to pick (0: no limit)");
    ImGui::SliderInt("##legendary", &legendary, 0, 200, "legendary weight %d");
    ImGui::SliderInt("##match", &match, 1, 20, "match seed %d (start over)");
    ImGui::PopItemWidth();
    demo.endSide();

    demo.lookFor({{"Pick Sharp blade, then go on", "Only now can Twin blades be offered: they need it."},
                  {"Pick Iron plates", "Glass cannon is never offered any more. The other way round it is the same."},
                  {"Reroll", "The cards that were shown don't come back while there are others."},
                  {"Let the time run out", "The first card is taken, on the same tick for everyone."},
                  {"Start over", "The same match seed offers the same cards again."}});
    demo.events();
    demo.code("MEALKIT_FIELD(upgrades::Upgrades, upgrades, {}, \"Upgrades\");       // in PlayerSlot\n"
              "\n"
              "upgrades::seed(slot.upgrades, matchSeed, player);                   // at match start\n"
              "upgrades::offer(slot.upgrades, book, tuning.upgrades, round, tick); // when a round ends\n"
              "upgrades::pick(slot.upgrades, book, press.choice);                  // from the player's confirmed command\n"
              "const u32 taken = upgrades::step(slot.upgrades, book, tick);        // every tick: the time limit\n"
              "speed *= upgrades::multiplier(slot.upgrades, upgrades::kSpeed);");
}
