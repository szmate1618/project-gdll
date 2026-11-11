#include "host_setup_view.hpp"
#include <RmlUi/Core.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Elements/ElementFormControlSelect.h>
#include <algorithm>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace multiplayer {
namespace {
void text(Rml::Element& element, const std::string& value) {
    element.SetInnerRML(Rml::StringUtilities::EncodeRml(value));
}
std::string hourLabel(double hour) {
    const int minutes = int(hour * 60);
    std::ostringstream label;
    label << std::setfill('0') << std::setw(2) << minutes / 60 << ':' << std::setw(2) << minutes % 60;
    return label.str();
}
std::string settingValue(double value) {
    std::ostringstream result;
    result.imbue(std::locale::classic());
    result << std::setprecision(std::numeric_limits<double>::max_digits10) << value;
    return result.str();
}
}
HostSetupView::HostSetupView(Rml::ElementDocument& document, const Options& defaults,
                           const std::vector<std::filesystem::path>& directories) : document_(document), setup_(defaults, directories) {
    std::string categories;
    for (const auto& category : hostScenarioCategories) {
        const auto count = std::count_if(setup_.scenarios().begin(), setup_.scenarios().end(), [&](const auto& scenario) {
            return scenario.category == category.category;
        });
        categories += "<button class=\"host-category\" data-category=\"" + std::to_string(int(category.category)) + "\">" +
            category.name + "<span>" + (count ? std::to_string(count) + (count == 1 ? " scenario" : " scenarios") : "No scenarios yet") +
            "</span></button>";
    }
    element("host-categories").SetInnerRML(categories);
    std::string rows;
    for (std::size_t i = 0; i < setup_.scenarios().size(); ++i) {
        const auto& scenario = setup_.scenarios()[i];
        rows += "<button class=\"host-scenario\" data-scenario=\"" + std::to_string(i) + "\">" +
            Rml::StringUtilities::EncodeRml(scenario.name) + "<span>" + std::to_string(scenario.count) + " zombies" +
            (scenario.error.empty() ? "" : " / unavailable") + "</span></button>";
    }
    element("host-scenario-list").SetInnerRML(rows);
    auto& dogs = dynamic_cast<Rml::ElementFormControlSelect&>(element("host-dogs"));
    for (const auto count : {0u,10u,100u,1000u}) dogs.Add(count ? std::to_string(count) + " dogs" : "Disabled",std::to_string(count));
    if (defaults.dogCount != 0 && defaults.dogCount != 10 && defaults.dogCount != 100 && defaults.dogCount != 1000)
        dogs.Add(std::to_string(defaults.dogCount) + " dogs",std::to_string(defaults.dogCount));
    for (const auto& scenario : setup_.scenarios()) if (scenario.authoredDogs)
        dogs.Add(std::to_string(*scenario.authoredDogs) + " scenario dogs",std::to_string(*scenario.authoredDogs));
    auto& time = dynamic_cast<Rml::ElementFormControlSelect&>(element("host-start-time"));
    for (const auto hour : {6., 12., 18., 0.}) time.Add(hourLabel(hour), settingValue(hour));
    if (defaults.dayNight.startHour != 6 && defaults.dayNight.startHour != 12 && defaults.dayNight.startHour != 18 && defaults.dayNight.startHour != 0)
        time.Add(hourLabel(defaults.dayNight.startHour), settingValue(defaults.dayNight.startHour));
    auto& cycle = dynamic_cast<Rml::ElementFormControlSelect&>(element("host-day-cycle"));
    cycle.Add("20-minute day", settingValue(1200.)); cycle.Add("Fixed time", settingValue(0.));
    if (defaults.dayNight.dayLengthSeconds != 0 && defaults.dayNight.dayLengthSeconds != 1200)
        cycle.Add(std::to_string(int(defaults.dayNight.dayLengthSeconds)) + "-second day", settingValue(defaults.dayNight.dayLengthSeconds));
    text(element("host-map"), "Map: " + defaults.map.filename().string());
    syncOptions(); refresh();
    document_.AddEventListener("click", this); document_.AddEventListener("change", this);
}
HostSetupView::~HostSetupView() {
    document_.RemoveEventListener("click", this); document_.RemoveEventListener("change", this);
}
Rml::Element& HostSetupView::element(const char* id) const {
    auto* result = document_.GetElementById(id);
    if (!result) throw std::runtime_error(std::string("Missing host setup element: ") + id);
    return *result;
}
void HostSetupView::syncOptions() {
    dynamic_cast<Rml::ElementFormControlSelect&>(element("host-dogs")).SetValue(std::to_string(setup_.dogCount));
    dynamic_cast<Rml::ElementFormControlInput&>(element("setup-port")).SetValue(setup_.port);
    dynamic_cast<Rml::ElementFormControlSelect&>(element("host-start-time")).SetValue(settingValue(setup_.startHour));
    dynamic_cast<Rml::ElementFormControlSelect&>(element("host-day-cycle")).SetValue(settingValue(setup_.dayLengthSeconds));
}
void HostSetupView::selectCategory(HostScenarioCategory category) {
    if (category_ == category) return;
    category_ = category;
    const auto& scenarios = setup_.scenarios();
    if (scenarios[setup_.selected].category != category_) {
        const auto found = std::find_if(scenarios.begin(), scenarios.end(), [&](const auto& scenario) {
            return scenario.category == category_;
        });
        if (found != scenarios.end()) setup_.selected = std::size_t(found - scenarios.begin());
    }
    element("host-scenario-list").SetScrollTop(0);
    refresh();
}
bool HostSetupView::canStart() const {
    const auto& scenario = setup_.scenarios().at(setup_.selected);
    // Starting revalidates files, including requirements restored since the catalog was loaded.
    return scenario.category == category_;
}
void HostSetupView::refresh() {
    const auto& scenario = setup_.scenarios().at(setup_.selected);
    const bool empty = scenario.category != category_;
    element("host-screen").SetClass("empty-category", empty);
    auto& categories = element("host-categories");
    for (int i = 0; i < categories.GetNumChildren(); ++i)
        categories.GetChild(i)->SetClass("selected", hostScenarioCategories[std::size_t(i)].category == category_);
    for (const auto& category : hostScenarioCategories) if (category.category == category_) {
        text(element("host-empty-title"), category.name);
        text(element("host-empty-detail"), std::string("There are no ") +
            (category_ == HostScenarioCategory::Racing ? "racing scenarios" : "training missions") + " available yet.");
    }
    auto& start = element("host-start");
    const bool disabled = !canStart();
    if (disabled) start.SetAttribute("disabled", true); else start.RemoveAttribute("disabled");
    start.SetPseudoClass("disabled", disabled);
    start.SetProperty("tab-index", disabled ? "none" : "auto");
    if (disabled && document_.GetContext()->GetFocusElement() == &start) start.Blur();
    auto& dogs = dynamic_cast<Rml::ElementFormControlSelect&>(element("host-dogs"));
    dogs.SetDisabled(scenario.authoredDogs.has_value());
    const auto dogCount = scenario.authoredDogs.value_or(setup_.dogCount);
    if (dogs.GetValue() != std::to_string(dogCount)) dogs.SetValue(std::to_string(dogCount));
    auto& list = element("host-scenario-list");
    for (int i = 0; i < list.GetNumChildren(); ++i) {
        auto& row = *list.GetChild(i);
        row.SetClass("selected", !empty && std::size_t(i) == setup_.selected);
        row.SetClass("outside-category", setup_.scenarios()[std::size_t(i)].category != category_);
    }
    text(element("host-scenario-name"), scenario.name);
    text(element("host-scenario-detail"), scenario.description);
    text(element("host-population"), std::to_string(scenario.count) + " zombies / " +
        (scenario.traveling ? "traveling groups" : "no scripted travel"));
    text(element("host-requirements"), scenario.error.empty() ?
        (scenario.traveling ? "Uses prepared navigation for this map." : "No navigation data required.") : scenario.error);
    element("host-requirements").SetClass("unavailable", !scenario.error.empty());
    text(element("host-birds"), setup_.birds ? "BIRDS: ON" : "BIRDS: OFF");
    element("host-birds").SetClass("active", setup_.birds);
    text(element("host-summary"), empty ? "Choose another category to start a session." :
        scenario.name + " / " + std::to_string(dogCount) + " dogs / Birds " + (setup_.birds ? "on" : "off") + " / " + hourLabel(setup_.startHour));
}
void HostSetupView::ProcessEvent(Rml::Event& event) {
    if (event.GetId() == Rml::EventId::Change) {
        const auto& id = event.GetTargetElement()->GetId();
        if (id == "setup-port") setup_.port = dynamic_cast<Rml::ElementFormControlInput&>(element("setup-port")).GetValue();
        else if (id == "host-dogs") {
            if (setup_.scenarios().at(setup_.selected).authoredDogs) return;
            const auto count = std::stoul(dynamic_cast<Rml::ElementFormControlSelect&>(element("host-dogs")).GetValue());
            if (count == setup_.dogCount) return;
            setup_.dogCount = count;
        }
        else if (id == "host-start-time") setup_.startHour = std::stod(dynamic_cast<Rml::ElementFormControlSelect&>(element("host-start-time")).GetValue());
        else if (id == "host-day-cycle") setup_.dayLengthSeconds = std::stod(dynamic_cast<Rml::ElementFormControlSelect&>(element("host-day-cycle")).GetValue());
        else return;
        refresh(); return;
    }
    if (event.GetId() != Rml::EventId::Click) return;
    for (auto* target = event.GetTargetElement(); target && target != &document_; target = target->GetParentNode()) {
        if (target->HasAttribute("data-category")) {
            selectCategory(static_cast<HostScenarioCategory>(std::stoi(target->GetAttribute<Rml::String>("data-category", "0"))));
            return;
        }
        if (target->HasAttribute("data-scenario")) {
            setup_.selected = std::stoul(target->GetAttribute<Rml::String>("data-scenario", "0"));
            refresh(); return;
        }
        if (target->GetId() == "host-birds") { setup_.birds = !setup_.birds; refresh(); return; }
        if (target->GetId() == "host-reset") { setup_.restoreOptions(); syncOptions(); refresh(); return; }
    }
}
ServerOptions HostSetupView::options(bool singlePlayer) {
    if (setup_.scenarios().at(setup_.selected).category != category_)
        throw std::runtime_error("Choose a scenario in this category.");
    setup_.port = dynamic_cast<Rml::ElementFormControlInput&>(element("setup-port")).GetValue();
    return setup_.options(singlePlayer);
}
} // namespace multiplayer
