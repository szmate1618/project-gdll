#pragma once
#include "character_outfit.hpp"
#include <string>
namespace Rml { class ElementDocument; class Element; class Event; class ElementFormControlInput; }

namespace multiplayer {
class CharacterCreation;
class ClothesView {
public:
    ClothesView(Rml::ElementDocument& document, CharacterCreation& creation);
    void refresh(bool reset);
    bool handle(Rml::Event& event);
    bool valid() const;
private:
    Rml::Element& element(const std::string& id) const;
    void rows();
    void inspect();
    Rml::ElementDocument& document_;
    CharacterCreation& creation_;
    Rml::ElementFormControlInput* input_;
    viewer::ClothingSlot slot_ = viewer::ClothingSlot::Upper;
    int channel_ = 0;
    bool syncInput_ = true, refreshPending_ = true;
    const viewer::ClothingStyle* lastStyle_ = nullptr;
};
} // namespace multiplayer
