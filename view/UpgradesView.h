#pragma once

#include "upgrades/sim/Upgrades.h"

#include <optional>
#include <string>
#include <string_view>

// The cards of an open offer for a view model (assets/ui/upgrade_offer.ui). Fill it every frame with fill(); press() turns its buttons into
// the command the game sends.
namespace upgrades {

MEALKIT_STRUCT(CardVm) {
    MEALKIT_FIELD(std::string, title, {}, "Title");
    MEALKIT_FIELD(std::string, about, {}, "Description");
    MEALKIT_FIELD(std::string, icon, {}, "Picture");
    MEALKIT_FIELD(bool, hasIcon, false, "Has a picture");
    MEALKIT_FIELD(Rarity, rarity, Rarity::Common, "Rarity (for colors)");
    MEALKIT_FIELD(std::string, rarityText, {}, "Rarity in the player's language");
    MEALKIT_FIELD(std::string, stacks, {}, "Stacks the player has, \"2 / 5\"");
    MEALKIT_FIELD(bool, stackable, false, "Can be taken more than once (show the stacks)");
    MEALKIT_FIELD(std::string, key, {}, "Key to press, \"1\"");
};

MEALKIT_VIEWMODEL(UpgradesVm) {
    MEALKIT_FIELD(bool, open, false, "An offer is open");
    MEALKIT_FIELD(u32, round, 0, "Round");
    MEALKIT_FIELD(bool, timed, false, "The first card is taken when the time is up");
    MEALKIT_FIELD(u32, seconds, 0, "Seconds left");
    MEALKIT_FIELD(u32, rerolls, 0, "Rerolls left");
    MEALKIT_FIELD(bool, canReroll, false, "A reroll would show other cards");
    MEALKIT_LIST(CardVm, cards, kMaxChoices, "Cards");
};

// Text of a key: the strings file line when there is one, otherwise the text itself (as written in the file).
// `strings` is anything with has(key) and get(key), such as ctx.strings (mealkit::loc::Strings).
template <class Strings>
inline std::string_view textOf(const Strings& strings, const std::string& key) {
    if (key.empty()) return {};
    if (strings.has(key)) return strings.get(key);
    return key;
}

inline const char* rarityKey(Rarity rarity) {
    static constexpr const char* kKeys[kRarities] = {"upgrades.common", "upgrades.rare", "upgrades.epic", "upgrades.legendary"};
    return kKeys[static_cast<u32>(rarity) < kRarities ? static_cast<u32>(rarity) : 0];
}

template <class Strings>
inline void fill(UpgradesVm& vm, const Upgrades& u, const Book& book, const mealkit::sim::Table<UpgradeRow>& table, u32 tick, const Strings& strings) {
    vm.open = isOpen(u);
    vm.cardsCount = 0;
    vm.round = u.round;
    vm.rerolls = u.rerolls;
    vm.canReroll = canReroll(u, book);
    vm.timed = vm.open && u.deadline.readyTick != 0;
    const u32 rate = mealkit::reflect::tickRate();
    vm.seconds = rate ? (remaining(u, tick) + rate - 1) / rate : 0; // 0 only when the time is up
    for (u32 c = 0; c < u.choices && c < kMaxChoices; ++c) {
        const u32 upgrade = u.choice[c];
        if (upgrade >= book.count || upgrade >= table.size()) continue;
        const UpgradeRow& row = table[upgrade];
        CardVm& card = vm.cards[vm.cardsCount++];
        card.title.assign(textOf(strings, row.title.empty() ? table.id(upgrade) : row.title));
        card.about.assign(textOf(strings, row.about));
        card.icon = row.icon;
        card.hasIcon = !row.icon.empty();
        card.rarity = row.rarity;
        card.rarityText.assign(textOf(strings, rarityKey(row.rarity)));
        card.stackable = book.upgrade[upgrade].maxStacks > 1;
        card.stacks = std::to_string(u.stacks[upgrade]) + " / " + std::to_string(book.upgrade[upgrade].maxStacks);
        card.key = std::to_string(c + 1);
    }
}

// The command for a press on what is shown now. choice: which card, for Pick (0: the first)
inline UpgradePress pressed(const Upgrades& u, PressKind kind, u32 choice = 0) {
    UpgradePress out;
    out.offer = u.offer;
    out.kind = kind;
    out.choice = choice;
    return out;
}

// The press of this frame's screen buttons, if there was one. `actions` is ctx.ui.actions()
template <class Actions>
inline std::optional<UpgradePress> press(const Upgrades& u, const Actions& actions) {
    if (!isOpen(u)) return std::nullopt;
    for (const auto& a : actions) {
        if (a.name == "upgrades.pick" && a.listIndex >= 0) return pressed(u, PressKind::Pick, static_cast<u32>(a.listIndex));
        if (a.name == "upgrades.reroll") return pressed(u, PressKind::Reroll);
        if (a.name == "upgrades.skip") return pressed(u, PressKind::Skip);
    }
    return std::nullopt;
}

} // namespace upgrades
