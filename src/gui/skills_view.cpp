#include "skills_view.hpp"
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/StringUtilities.h>
#include <stdexcept>

namespace viewer {
void populateMeleeSkills(Rml::ElementDocument& document, const std::vector<MeleeSkill>& skills) {
    auto* host = document.GetElementById("melee-skill-entries");
    auto* count = document.GetElementById("skills-count");
    if (!host || !count) throw std::runtime_error("Missing melee skill list");
    count->SetInnerRML(std::to_string(skills.size()) + (skills.size() == 1 ? " ACTION" : " ACTIONS"));
    std::string contents;
    for (const auto& skill : skills)
        contents += "<div class='skill-entry' data-skill='" + skill.id + "'>"
            "<div class='skill-square'>" + std::string(skill.id == "punch" ? "<div class='skill-symbol fists'></div>" :
                skill.id == "kick" ? "<div class='skill-symbol kick'></div>" :
                skill.id == "axe" ? "<div class='skill-symbol axe'></div>" :
                skill.id == "sword" ? "<div class='skill-symbol sword'></div>" :
                skill.id == "object_handling" ? "<div class='skill-symbol handling'></div>" : "") + "</div><div class='skill-name'>" +
            Rml::StringUtilities::EncodeRml(skill.name) + "</div></div>";
    if (skills.empty()) contents = "<div class='skills-empty'>No melee skills available</div>";
    host->SetInnerRML(contents);
}
} // namespace viewer
