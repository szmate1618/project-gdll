#pragma once
#include "character_canvas.hpp"
#include <RmlUi/Core.h>
#include <charconv>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace multiplayer::characterControls {
inline std::optional<CharacterCanvas::Color> parseColor(std::string text) {
    if (!text.empty() && text.front() == '#') text.erase(0, 1);
    if (text.size() != 6) return {};
    unsigned value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value, 16);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) return {};
    return CharacterCanvas::Color{std::uint8_t(value >> 16), std::uint8_t(value >> 8), std::uint8_t(value), 255};
}
inline std::string hex(CharacterCanvas::Color color) {
    std::ostringstream text; text << '#' << std::hex << std::uppercase << std::setfill('0');
    for (int i = 0; i < 3; ++i) text << std::setw(2) << int(color[i]);
    return text.str();
}
inline void text(Rml::Element& element, const std::string& value) {
    const auto encoded = Rml::StringUtilities::EncodeRml(value);
    if (element.GetInnerRML() != encoded) element.SetInnerRML(encoded);
}
inline Rml::Element& get(Rml::ElementDocument& document, const Rml::String& id) {
    auto* result = document.GetElementById(id);
    if (!result) throw std::runtime_error("Missing character editor element: " + id);
    return *result;
}
} // namespace multiplayer::characterControls
