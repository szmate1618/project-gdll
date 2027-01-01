#pragma once

#include <charconv>
#include <cstdint>
#include <string_view>
#include <string>

namespace viewer {
// Scoped to a single world. Zero denotes a definition or an empty reference.
using ItemId = std::uint64_t;

// Only text boundaries (HUD attributes, crafted files) need decimal parsing.
inline ItemId parseItemId(std::string_view text) {
    if (text.empty() || text.front() == '0') return 0;
    ItemId id = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, id);
    return result.ec == std::errc{} && result.ptr == end ? id : 0;
}

// A hotbar entry points to either an item or a registered skill.
struct Shortcut {
    ItemId item = 0;
    std::string skill;
    Shortcut() = default;
    Shortcut(ItemId id) : item(id) {}
    static Shortcut forSkill(const std::string& name) {
        Shortcut result;
        result.skill = name;
        return result;
    }
    bool empty() const { return !item && skill.empty(); }
    friend bool operator==(const Shortcut& a, const Shortcut& b) {
        return a.item == b.item && a.skill == b.skill;
    }
    friend bool operator!=(const Shortcut& a, const Shortcut& b) { return !(a == b); }
};
} // namespace viewer
