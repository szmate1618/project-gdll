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
    category_=setup_.scenarios().at(setup_.selected).category;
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
        const auto detail = scenario.category == HostScenarioCategory::Campaign ? "3 missions / Saved group runs" : scenario.category == HostScenarioCategory::Arena ? "Survival waves / Axe only" : scenario.category == HostScenarioCategory::Racing ?
            (scenario.path.empty() ? "Generate from a seed" : "Installed race") : std::to_string(scenario.count) + " zombies";
        rows += "<button class=\"host-scenario\" data-scenario=\"" + std::to_string(i) + "\">" +
            Rml::StringUtilities::EncodeRml(scenario.name) + "<span>" + detail +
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
    auto& generators = dynamic_cast<Rml::ElementFormControlSelect&>(element("race-generator"));
    generators.Add("Default", "default");
    generators.Add("In-town", "in-town");
    auto& cars = dynamic_cast<Rml::ElementFormControlSelect&>(element("race-car"));
    for (const auto& car : setup_.raceCars()) cars.Add(car.name, car.id);
    text(element("host-map"), "Map: " + defaults.map.filename().string());
    refreshCampaignRuns(); syncOptions(); refresh();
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
    dynamic_cast<Rml::ElementFormControlInput&>(element("race-seed")).SetValue(setup_.raceSeed);
    dynamic_cast<Rml::ElementFormControlSelect&>(element("race-generator")).SetValue(setup_.raceGenerator);
    dynamic_cast<Rml::ElementFormControlSelect&>(element("race-car")).SetValue(setup_.raceCar);
    dynamic_cast<Rml::ElementFormControlInput&>(element("race-laps")).SetValue(setup_.raceLaps);
}
void HostSetupView::selectCategory(HostScenarioCategory category) {
    if (category_ == category) return;
    const auto& scenarios = setup_.scenarios();
    if (scenarios[setup_.selected].category == category_)
        categorySelections_[std::size_t(category_)] = setup_.selected;
    category_ = category;
    if (category_==HostScenarioCategory::Campaign) refreshCampaignRuns();
    if (scenarios[setup_.selected].category != category_) {
        const auto previous = categorySelections_[std::size_t(category_)];
        if (previous < scenarios.size() && scenarios[previous].category == category_) setup_.selectScenario(previous);
        else {
            const auto found = std::find_if(scenarios.begin(), scenarios.end(), [&](const auto& scenario) {
                return scenario.category == category_;
            });
            if (found != scenarios.end()) setup_.selectScenario(std::size_t(found - scenarios.begin()));
        }
    }
    element("host-scenario-list").SetScrollTop(0);
    refresh();
}
bool HostSetupView::canStart() const {
    const auto& scenario = setup_.scenarios().at(setup_.selected);
    // Starting revalidates files, including requirements restored since the catalog was loaded.
    if (category_==HostScenarioCategory::Campaign) {
        if (!scenario.error.empty()) return false;
        for (const auto& run:campaignRuns_) if (run.id==setup_.campaignRun && run.completed==campaignMissionCount) return false;
    }
    return scenario.category == category_;
}
void HostSetupView::refreshCampaignRuns() {
    auto& runs=dynamic_cast<Rml::ElementFormControlSelect&>(element("campaign-run"));
    runs.RemoveAll(); runs.Add("New campaign run","");
    try {
        campaignRuns_=CampaignSaves(setup_.campaignDirectory).list();
        for (const auto& run:campaignRuns_)
            runs.Add(run.name+" / "+std::to_string(run.completed)+" of 3 complete",run.id);
        text(element("campaign-error"),"");
    } catch (const std::exception& error) { text(element("campaign-error"),error.what()); }
    runs.SetValue(setup_.campaignRun);
    dynamic_cast<Rml::ElementFormControlInput&>(element("campaign-name")).SetValue(setup_.campaignName);
}
void HostSetupView::refreshCampaignProgress() { refreshCampaignRuns(); refresh(); }
void HostSetupView::refreshCampaign() {
    std::uint32_t completed=0;
    for (const auto& run:campaignRuns_) if (run.id==setup_.campaignRun) completed=run.completed;
    text(element("campaign-next"),campaignMissionTitle(completed));
    text(element("campaign-brief"),campaignMissionBriefing(completed));
    text(element("campaign-progress"),std::to_string(completed)+" / 3 MISSIONS COMPLETED");
    element("host-screen").SetClass("new-campaign-run",setup_.campaignRun.empty());
    const auto& scenario=setup_.scenarios().at(setup_.selected);
    if (!scenario.error.empty()) text(element("campaign-error"),scenario.error);
}
void HostSetupView::refreshRace(const HostScenario& scenario) {
    text(element("race-name"), scenario.name);
    if (scenario.path.empty()) {
        const bool inTown = setup_.raceGenerator == "in-town";
        text(element("race-detail"), inTown ? "Find a repeatable circuit on the current level's roads." :
            "Generate a new landscape and racing circuit from this seed.");
        text(element("race-level"), inTown ? "Level: current level" : "Level: generated landscape");
    } else {
        text(element("race-detail"), scenario.race ? "Choose the shared car and lap count for this circuit." : scenario.description);
        text(element("race-level"), scenario.race ? "Level: " + scenario.race->level.generic_string() : "Level: unavailable");
    }
    text(element("race-route-summary"), scenario.race ?
        std::to_string(scenario.race->checkpoints.size()) + " checkpoints / " +
        std::to_string(scenario.race->starts.size()) + " starting positions" : "Race details could not be loaded.");
    text(element("race-requirements"), scenario.error.empty() ?
        "Complete every checkpoint before crossing the start / finish line." : scenario.error);
    element("race-requirements").SetClass("unavailable", !scenario.error.empty());
    auto& cars = dynamic_cast<Rml::ElementFormControlSelect&>(element("race-car"));
    if (cars.GetValue() != setup_.raceCar) cars.SetValue(setup_.raceCar);
    auto& laps = dynamic_cast<Rml::ElementFormControlInput&>(element("race-laps"));
    if (laps.GetValue() != setup_.raceLaps) laps.SetValue(setup_.raceLaps);
}
void HostSetupView::refresh() {
    const auto& scenario = setup_.scenarios().at(setup_.selected);
    const bool empty = scenario.category != category_;
    const bool racing = category_ == HostScenarioCategory::Racing;
    const bool arena = category_ == HostScenarioCategory::Arena;
    const bool campaign = category_ == HostScenarioCategory::Campaign;
    element("host-screen").SetClass("campaign",campaign);
    if (campaign) refreshCampaign();
    element("host-screen").SetClass("arena",arena);
    element("host-screen").SetClass("empty-category", empty);
    element("host-screen").SetClass("racing", racing);
    element("host-screen").SetClass("generated-race", racing && scenario.path.empty());
    if (racing) refreshRace(scenario);
    const auto capacity = racing && scenario.race ? scenario.race->starts.size() : viewer::raceMaximumPlayers;
    text(element("host-capacity"), "UP TO " + std::to_string(capacity) + (capacity == 1 ? " PLAYER" : " PLAYERS"));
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
    text(element("host-population"), arena ? "Waves: 1, 2, 3... zombies / Reference axe only" : std::to_string(scenario.count) + " zombies / " +
        (scenario.traveling ? "traveling groups" : "no scripted travel"));
    text(element("host-requirements"), scenario.error.empty() ?
        (arena ? "40 x 20 m court / 3 x 2 m goals / Highest wave saved" :
        scenario.traveling ? "Uses prepared navigation for this map." : "No navigation data required.") : scenario.error);
    element("host-requirements").SetClass("unavailable", !scenario.error.empty());
    text(element("host-birds"), setup_.birds ? "BIRDS: ON" : "BIRDS: OFF");
    element("host-birds").SetClass("active", setup_.birds);
    text(element("host-summary"), empty ? "Choose another category to start a session." : racing ?
        scenario.name + " / " + (scenario.path.empty() ? (setup_.raceGenerator == "in-town" ? "In-town / " : "Default / ") : "") +
        setup_.raceLaps + " laps / Same car for every player" : arena ?
        "Futsal arena / Cooperative waves / Reference axe only" :
        campaign ? "Máriabesnyő / Separate runs for each group / Progress saved on this host" :
        scenario.name + " / " + std::to_string(dogCount) + " dogs / Birds " + (setup_.birds ? "on" : "off") + " / " + hourLabel(setup_.startHour));
}
void HostSetupView::ProcessEvent(Rml::Event& event) {
    if (event.GetId() == Rml::EventId::Change) {
        const auto& id = event.GetTargetElement()->GetId();
        if (id=="campaign-run") setup_.campaignRun=dynamic_cast<Rml::ElementFormControlSelect&>(element("campaign-run")).GetValue();
        else if (id=="campaign-name") setup_.campaignName=dynamic_cast<Rml::ElementFormControlInput&>(element("campaign-name")).GetValue();
        else if (id == "setup-port") setup_.port = dynamic_cast<Rml::ElementFormControlInput&>(element("setup-port")).GetValue();
        else if (id == "host-dogs") {
            if (setup_.scenarios().at(setup_.selected).authoredDogs) return;
            const auto count = std::stoul(dynamic_cast<Rml::ElementFormControlSelect&>(element("host-dogs")).GetValue());
            if (count == setup_.dogCount) return;
            setup_.dogCount = count;
        }
        else if (id == "host-start-time") setup_.startHour = std::stod(dynamic_cast<Rml::ElementFormControlSelect&>(element("host-start-time")).GetValue());
        else if (id == "host-day-cycle") setup_.dayLengthSeconds = std::stod(dynamic_cast<Rml::ElementFormControlSelect&>(element("host-day-cycle")).GetValue());
        else if (id == "race-seed") setup_.raceSeed = dynamic_cast<Rml::ElementFormControlInput&>(element("race-seed")).GetValue();
        else if (id == "race-generator") setup_.raceGenerator = dynamic_cast<Rml::ElementFormControlSelect&>(element("race-generator")).GetValue();
        else if (id == "race-car") setup_.raceCar = dynamic_cast<Rml::ElementFormControlSelect&>(element("race-car")).GetValue();
        else if (id == "race-laps") setup_.raceLaps = dynamic_cast<Rml::ElementFormControlInput&>(element("race-laps")).GetValue();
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
            setup_.selectScenario(std::stoul(target->GetAttribute<Rml::String>("data-scenario", "0")));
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
    setup_.raceSeed = dynamic_cast<Rml::ElementFormControlInput&>(element("race-seed")).GetValue();
    setup_.raceLaps = dynamic_cast<Rml::ElementFormControlInput&>(element("race-laps")).GetValue();
    setup_.campaignName=dynamic_cast<Rml::ElementFormControlInput&>(element("campaign-name")).GetValue();
    const auto result=setup_.options(singlePlayer);
    if (result.scene.campaignMode) { refreshCampaignRuns(); refresh(); }
    return result;
}
} // namespace multiplayer
