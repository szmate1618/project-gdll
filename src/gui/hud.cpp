#include "hud.hpp"
#include "hud_recording.hpp"
#include "fps_controller.hpp"
#include "hud_render_interface.hpp"
#include "hud_backdrop.hpp"
#include "ui_runtime.hpp"
#include "inventory_view.hpp"
#include "inventory_interaction.hpp"
#include "equipment_drawer.hpp"
#include "crafting_menu.hpp"
#include "sleep_drawer.hpp"
#include "action_hotbar.hpp"
#include "weapons.hpp"
#include "hotbar_interaction.hpp"
#include "item_previews.hpp"
#include "application_paths.hpp"
#include "skills_view.hpp"
#include "loadout_navigation.hpp"
#include "settings_view.hpp"
#include "voice_view.hpp"
#include "health_view.hpp"
#include "gui/map_view.hpp"
#include "map_markers.hpp"
#include "presentation_viewport.hpp"
#include "inventory/player_inventory.hpp"
#include "player_attributes.hpp"
#include <RmlUi/Core.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace viewer {
std::string movementStatus(const FPSController& player) {
    const auto& water = player.water();
    if (water.breath < PlayerWater::fullBreath)
        return "AIR " + std::to_string(int(100*water.breath/PlayerWater::fullBreath)) + "%";
    if (water.swimming) return "SWIM";
    return player.stance() == PlayerStance::Prone ? "PRONE" :
           player.stance() == PlayerStance::Crouched ? "CROUCH" : "STAND";
}

namespace {
bool hudActive = false; // One gameplay HUD at a time, sharing the application UI runtime.

struct BackdropGroup { const char* id; bool textOnly; };
constexpr std::array<BackdropGroup, 25> backdropGroups{{
    {"compass", false}, {"coordinates", false}, {"map-caption", true}, {"vitals", false},
    {"mode-status", false}, {"movement-status", false}, {"speed-status", false}, {"weapon", false},
    {"prompt", true}, {"capture", true}, {"selection-hint", true}, {"weapon-switch", false},
    {"command-title", true}, {"command-hint", true}, {"command-cancel-hint", true},
    {"voice-panel", false},
    {"command-danger", false}, {"command-move", false}, {"command-mark", false}, {"command-backup", false},
    {"command-page-inventory", false}, {"command-page-skills", false}, {"command-page-health", false},
    {"command-page-map", false}, {"command-page-settings", false}
}};
static_assert(backdropGroups.size() == HudBackdrop::maxGroups);

// Text labels use their laid-out lines, avoiding a wide panel across an
// otherwise empty centered container. All bounds are framebuffer pixels, Y down.
glm::vec4 backdropBounds(Rml::Element& element, bool textOnly) {
    if (!element.IsVisible(true)) return {};
    if (!textOnly) {
        const auto p = element.GetAbsoluteOffset(Rml::BoxArea::Border);
        const auto size = element.GetBox().GetSize(Rml::BoxArea::Border);
        return {p.x, p.y, size.x, size.y};
    }
    glm::vec2 minimum{0}, maximum{0};
    bool found = false;
    for (int childIndex = 0; childIndex < element.GetNumChildren(); ++childIndex) {
        auto* child = dynamic_cast<Rml::ElementText*>(element.GetChild(childIndex));
        if (!child || child->GetText().empty()) continue;
        const auto absolute = child->GetAbsoluteOffset();
        const auto& metrics = Rml::GetFontEngineInterface()->GetFontMetrics(child->GetFontFaceHandle());
        for (const auto& line : child->GetLines()) {
            // RmlUi fills line.width during rendering, after our underlay.
            // Measure new lines once; subsequent frames reuse the rendered width.
            const float lineWidth = line.width > 0 ? line.width : Rml::ElementUtilities::GetStringWidth(child, line.text);
            const glm::vec2 size{lineWidth, metrics.ascent + metrics.descent};
            if (size.x <= 0 || size.y <= 0) continue;
            const glm::vec2 p{absolute.x + line.position.x, absolute.y + line.position.y - metrics.ascent};
            minimum = found ? glm::min(minimum, p) : p;
            maximum = found ? glm::max(maximum, p + size) : p + size;
            found = true;
        }
    }
    return found ? glm::vec4(minimum, maximum - minimum) : glm::vec4(0);
}

class SatelliteMapElement final : public Rml::Element {
public:
    explicit SatelliteMapElement(const Rml::String& tag) : Rml::Element(tag) {}
    std::vector<MapPlayer> players;
    std::vector<MapMark> marks;
    std::vector<glm::dvec2> checkpoints;
    glm::dvec2 center{0};
    bool available = false, cacheRoads = false;
    HudRenderInterface* renderer = nullptr; // Shared UI runtime; outlives this element.
protected:
    void OnRender() override {
        if (!renderer) return;
        const auto offset = GetAbsoluteOffset(Rml::BoxArea::Content), size = GetBox().GetSize(Rml::BoxArea::Content);
        renderer->drawMinimap(offset, size, cacheRoads);
        if (!available) return;
        const double density = GetContext()->GetDensityIndependentPixelRatio();
        Rml::Mesh mesh;
        appendMapMarkers(mesh, *this, players, marks, checkpoints, [&](glm::dvec2 world, double yaw) {
            return minimapMarker(world, yaw, center, {offset.x, offset.y}, {size.x, size.y}, density);
        }, density, true);
        if (!mesh.indices.empty()) {
            auto geometry = GetRenderManager()->MakeGeometry(std::move(mesh)); geometry.Render({0,0});
        }
    }
};

std::string speed(float metresPerSecond) {
    std::ostringstream result;
    result << std::fixed << std::setprecision(1) << std::max(0.f, metresPerSecond) * 3.6f << " km/h";
    return result.str();
}

std::string percentage(double percent) {
    std::ostringstream result;
    result << std::fixed << std::setprecision(0) << std::round(percent) << '%';
    return result.str();
}
} // namespace

struct Hud::Impl {
    std::shared_ptr<UiRuntime> runtime;
    HudRenderInterface& renderer;
    Rml::Context* context = nullptr;
    Rml::ElementDocument* document = nullptr;
    std::array<Rml::ElementDocument*, 6> screens{};
    std::unique_ptr<MissionMenu> missionMenu;
    std::vector<MissionMenuKey> missionKeys;
    Settings settings;
    std::unique_ptr<SettingsView> settingsView;
    std::unique_ptr<VoiceView> voiceView;
    std::unique_ptr<HealthView> healthView;
    PlayerInventory& inventory;
    std::unique_ptr<ItemPreviewsUi> itemPreviews;
    bool cacheGameplay = false, previewsStarted = false;
    float healthWidth = -1, staminaWidth = -1, strainWidth = -1, damageOpacity = -1;
    GroundItems* ground = nullptr;
    Weapons* weapons = nullptr;
    const CollisionWorld* collision = nullptr;
    std::unique_ptr<InventoryInteraction> inventoryInteraction;
    std::array<std::unique_ptr<HotbarInteraction>, 2> hotbarInteractions;
    std::unique_ptr<EquipmentDrawer> equipmentDrawer;
    std::unique_ptr<CraftingMenu> craftingMenu;
    std::unique_ptr<SleepDrawer> sleepDrawer;
    std::unique_ptr<MapViewUi> mapView;
    std::optional<MinimapSource> mapSource;
    MapLayers mapLayers;
    std::unique_ptr<CommandWheelView> commandWheel;
    std::unique_ptr<HudBackdrop> backdrop;
    std::array<Rml::Element*, backdropGroups.size()> backdropElements{};
    std::optional<double> lastBackdropTime;
    Rml::PropertyId backdropColorProperty = Rml::PropertyId::Invalid;
    std::unique_ptr<LoadoutNavigation> navigation;
    std::vector<HudPointerEvent> pointerEvents;
    glm::vec2 craftingPointer{.5f};
    std::vector<InventoryDragAction> craftingActions;
    std::vector<InventoryDragAction> menuInventoryActions; // Preserve gesture order across storage and shortcut controllers.
    bool hasSatelliteImage = false;
    std::filesystem::path sourceDirectory;
    HudScreen screen = HudScreen::Gameplay;
    std::unordered_map<std::string, Rml::Element*> elements;
    std::unordered_map<std::string, std::string> text;
    std::array<Rml::Element*, 24> ticks{};
    std::array<Rml::Element*, 6> directions{};
    int width = 0, height = 0, slot = -2, bearing = -1, selectionSlot = -1;

    Impl(const std::filesystem::path& directory, PlayerInventory& playerInventory, const std::filesystem::path& weaponModels)
        : runtime(UiRuntime::acquire(directory)), renderer(runtime->renderer()), inventory(playerInventory), sourceDirectory(directory) {
        if (hudActive) throw std::runtime_error("Only one HUD may own RmlUi at a time");
        try {
            context = Rml::CreateContext("game-hud", {1280, 720});
            if (!context) throw std::runtime_error("Cannot create HUD context");
            hudActive = true;
            const auto root = directory.parent_path();
            const auto models = !weaponModels.empty() ? weaponModels : root == std::filesystem::path(GD_PREVIEW_SOURCE_ROOT) ?
                std::filesystem::path(GD_PREVIEW_WEAPON_ASSETS) : root/"assets/weapons";
            itemPreviews = std::make_unique<ItemPreviewsUi>(models,root/"storage/previews",userDataDirectory()/"cache/item-previews");
            renderer.setItemPreviewLoader([this](const std::string& key) { return itemPreviews->image(key); });
            navigation = std::make_unique<LoadoutNavigation>(*context);
            static Rml::ElementInstancerGeneric<SatelliteMapElement> mapInstancer;
            Rml::Factory::RegisterElementInstancer("minimap", &mapInstancer);
            document = context->LoadDocument((directory / "hud.rml").generic_string());
            if (!document) throw std::runtime_error("Cannot load HUD layout: " + directory.string());
            voiceView = std::make_unique<VoiceView>(*document);
            backdropColorProperty = Rml::StyleSheetSpecification::GetPropertyId("hud-backdrop-color");
            for (const char* id : {"freehand-pointer", "heading", "north-coordinate", "east-coordinate", "movement", "mode", "speed",
                                    "equipment", "weapon", "weapon-icon", "mode-icon", "movement-icon", "loaded", "reserve", "prompt", "mission-objective", "mission-hint", "replay-notice", "bird-warning", "capture", "compass-scale", "map-caption", "switch-fill", "switch-countdown", "switch-label", "health-value", "health-fill", "stamina-value", "stamina-fill", "strain-value", "strain-fill", "damage-feedback"}) {
                auto* element = document->GetElementById(id);
                if (!element) throw std::runtime_error(std::string("Missing HUD element: ") + id);
                elements.emplace(id, element);
            }
            auto* minimap = dynamic_cast<SatelliteMapElement*>(document->GetElementById("minimap"));
            if (!minimap) throw std::runtime_error("Missing HUD minimap element");
            minimap->renderer = &renderer;
            std::string scale = "<div class=\"compass-rule\"></div>";
            for (std::size_t i = 0; i < ticks.size(); ++i)
                scale += "<div class=\"compass-tick\" id=\"tick-" + std::to_string(i) + "\"></div>";
            for (std::size_t i = 0; i < directions.size(); ++i)
                scale += "<div class=\"compass-label\" id=\"direction-" + std::to_string(i) + "\"></div>";
            elements.at("compass-scale")->SetInnerRML(scale);
            for (std::size_t i = 0; i < ticks.size(); ++i)
                ticks[i] = document->GetElementById("tick-" + std::to_string(i));
            for (std::size_t i = 0; i < directions.size(); ++i) {
                directions[i] = document->GetElementById("direction-" + std::to_string(i));
                elements.emplace("direction-" + std::to_string(i), directions[i]);
            }
            commandWheel = std::make_unique<CommandWheelView>(*document);
            equipmentDrawer = std::make_unique<EquipmentDrawer>(*document, inventory);
            craftingMenu = std::make_unique<CraftingMenu>(*document, inventory);
            sleepDrawer = std::make_unique<SleepDrawer>(*document, inventory);
            for (std::size_t i = 0; i < backdropGroups.size(); ++i) {
                backdropElements[i] = document->GetElementById(backdropGroups[i].id);
                if (!backdropElements[i]) throw std::runtime_error(std::string("Missing HUD backdrop group: ") + backdropGroups[i].id);
            }
            renderer.renderExternal([&] { backdrop = std::make_unique<HudBackdrop>(directory); });
            document->Show();
        } catch (...) {
            shutdown();
            throw;
        }
    }
    ~Impl() { shutdown(); }
    void shutdown() {
        renderer.setItemPreviewLoader({});
        missionMenu.reset();
        settingsView.reset();
        healthView.reset();
        navigation.reset();
        commandWheel.reset();
        mapView.reset();
        inventoryInteraction.reset();
        for (auto& interaction : hotbarInteractions) interaction.reset();
        equipmentDrawer.reset();
        craftingMenu.reset();
        sleepDrawer.reset();
        if (context) {
            Rml::RemoveContext("game-hud"); context = nullptr; hudActive = false;
            renderer.clearMinimap();
        }
    }
    void setText(const std::string& id, const std::string& value) {
        // Avoid invalidating text geometry/layout when the displayed value is unchanged.
        auto [entry, inserted] = text.emplace(id, value);
        if (!inserted && entry->second == value) return;
        entry->second = value;
        elements.at(id)->SetInnerRML(Rml::StringUtilities::EncodeRml(value));
    }
    void updateCompass(float yaw) {
        const int next = mapBearingDegrees(yaw);
        if (next == bearing) return;
        bearing = next;
        setText("heading", std::to_string(bearing) + "°");
        // Keep unwrapped angles for placement so crossing north scrolls smoothly.
        const int firstTick = static_cast<int>(std::floor((bearing - 111) / 10.f)) * 10;
        for (std::size_t i = 0; i < ticks.size(); ++i) {
            const int angle = firstTick + static_cast<int>(i) * 10;
            ticks[i]->SetProperty(Rml::PropertyId::Left, Rml::Property(222.f + (angle - bearing) * 2.f, Rml::Unit::DP));
            ticks[i]->SetClass("major", angle % 30 == 0);
        }
        constexpr std::array<const char*, 8> names{"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
        const int firstDirection = static_cast<int>(std::floor((bearing - 111) / 45.f));
        for (std::size_t i = 0; i < directions.size(); ++i) {
            const int index = firstDirection + static_cast<int>(i);
            const int offset = index * 45 - bearing;
            directions[i]->SetProperty(Rml::PropertyId::Left, Rml::Property(222.f + offset * 2.f, Rml::Unit::DP));
            directions[i]->SetClass("covered", std::abs(offset) < 20);
            setText("direction-" + std::to_string(i), names[(index % 8 + 8) % 8]);
        }
    }
    void showScreen(HudScreen next) {
        if (screen == next) return;
        const auto screenDocument = [&](HudScreen selected) {
            if (hudShowsGameplay(selected)) return document;
            constexpr std::array<const char*, 6> files{"inventory.rml", "skills.rml", "health.rml", "map.rml", "settings.rml", "mission-menu.rml"};
            const auto index = static_cast<std::size_t>(selected) - 1;
            auto*& page = screens.at(index);
            if (!page) {
                const char* file = files.at(index);
                page = context->LoadDocument((sourceDirectory / file).generic_string());
                if (!page) throw std::runtime_error(std::string("Cannot load HUD screen: ") + file);
                if (selected == HudScreen::Inventory || selected == HudScreen::Skills) {
                    populateActionHotbar(*page, inventory);
                }
                if (selected == HudScreen::Inventory) {
                    inventoryInteraction = std::make_unique<InventoryInteraction>(*page, inventory);
                    if (ground) inventoryInteraction->setGround(*ground, *weapons, *collision);
                }
                if (selected == HudScreen::Skills)
                    populateMeleeSkills(*page, loadMeleeSkills(sourceDirectory.parent_path()));
                if (selected == HudScreen::MissionMenu) missionMenu = std::make_unique<MissionMenu>(*page);
                if (selected == HudScreen::Settings) settingsView = std::make_unique<SettingsView>(*page, settings);
                if (selected == HudScreen::Health) healthView = std::make_unique<HealthView>(*page);
                if (selected == HudScreen::Map) {
                    mapView = std::make_unique<MapViewUi>(*page, renderer, mapLayers);
                    mapView->setSource(mapSource);
                    page->SetClass("has-satellite", hasSatelliteImage);
                }
            }
            return page;
        };
        auto* nextDocument = screenDocument(next);
        if (next != HudScreen::MissionMenu) missionKeys.clear();
        if (next == HudScreen::MissionMenu) missionMenu->open();
        if (next == HudScreen::Map) mapView->open();
        if (next == HudScreen::Crafting) {
            craftingMenu->open();
            equipmentDrawer->openForCrafting();
        } else craftingMenu->close();
        if (next == HudScreen::Inventory || next == HudScreen::Skills) {
            populateActionHotbar(*nextDocument, inventory);
            auto& interaction = hotbarInteractions[next == HudScreen::Inventory ? 0 : 1];
            if (!interaction) interaction = std::make_unique<HotbarInteraction>(*nextDocument, inventory);
        }
        for (auto& interaction : hotbarInteractions) if (interaction) interaction->cancel();
        navigation->cancel();
        if (screen == HudScreen::Inventory) {
            inventoryInteraction->close();
            auto actions = inventoryInteraction->takeActions();
            menuInventoryActions.insert(menuInventoryActions.end(), actions.begin(), actions.end());
            pointerEvents.clear();
        }
        if (screen == HudScreen::Map) { mapView->cancel(); pointerEvents.clear(); }
        screenDocument(screen)->Hide();
        document->SetClass("crafting-screen", next == HudScreen::Crafting);
        nextDocument->Show();
        if (next == HudScreen::Inventory) {
            auto* groundScroll = nextDocument->GetElementById("ground-scroll");
            groundScroll->SetScrollTop(0);
            // Reset RmlUi's outstanding wheel animation as well as the current offset.
            groundScroll->ScrollTo({0, 0}, Rml::ScrollBehavior::Auto);
        }
        screen = next;
    }
    void draw(const HudState& state, int newWidth, int newHeight, int presentationWidth, int presentationHeight, HudRecording* recording) {
        if (newWidth <= 0 || newHeight <= 0) return;
        if (width != newWidth || height != newHeight) {
            width = newWidth; height = newHeight;
            context->SetDimensions({width, height});
            // Scale the complete 1280x720 layout together, retaining corner anchors.
            context->SetDensityIndependentPixelRatio(std::min(float(width) / 1280, float(height) / 720));
        }
        const bool asleep = state.sleepPlan.asleep(state.localPlayer);
        showScreen(state.screen == HudScreen::MissionMenu ? state.screen : asleep ? HudScreen::Gameplay : state.screen);
        if (screen != HudScreen::Inventory && inventoryInteraction) inventoryInteraction->advanceHidden(state.seconds);
        // The spray can uses its inventory preview in the gameplay HUD. Keep draining
        // the initial preview queue and rediscover on every visible drawer frame.
        const bool skipPreviews = cacheGameplay && screen == HudScreen::Gameplay && !state.objectHandling &&
            state.selectionSlot < 0 && !spraySlot(state.slot);
        if (skipPreviews && previewsStarted) itemPreviews->advance();
        else {
            itemPreviews->discover(inventory,screen == HudScreen::Inventory && ground ? ground->nearby(state.feet) : std::vector<GroundItem>{});
            previewsStarted = true;
        }
        const auto presentation = presentationViewport(width, height,
            presentationWidth > 0 ? presentationWidth : width, presentationHeight > 0 ? presentationHeight : height);
        voiceView->update(state.voiceChat, state.voice, state.voiceSpeakers);
        if (settingsView) {
            if (screen != HudScreen::Settings) settingsView->stopMicrophoneTest();
            settingsView->setVoiceStatus(state.voice);
        }
        if (screen == HudScreen::MissionMenu) {
            const auto summary=state.missionMode==MissionMenuMode::Death ?
                majorInjurySummary(state) : state.missionDebriefing;
            missionMenu->configure(state.missionMode,state.missionName,state.missionNotice,summary,
                                   state.reportsEnabled,state.canSaveAndExit);
            for (const auto key : missionKeys) missionMenu->key(key);
            missionKeys.clear();
            renderer.render(*context, width, height, [&] { missionMenu->process(pointerEvents, width, height, presentation); });
            pointerEvents.clear(); return;
        }
        if (asleep) {
            renderer.render(*context, width, height, [&] {
                sleepDrawer->process(state, pointerEvents, width, height, presentation);
            });
            pointerEvents.clear();
            return;
        }
        if (!hudShowsGameplay(screen)) {
            if (screen == HudScreen::Health) healthView->update(state, inventory);
            sleepDrawer->close();
            backdrop->reset();
            lastBackdropTime.reset();
            renderer.render(*context, width, height, [&] {
                const auto events = navigation->process(*screens.at(static_cast<std::size_t>(screen) - 1), screen,
                    pointerEvents, width, height, presentation);
                if (screen == HudScreen::Inventory || screen == HudScreen::Skills) {
                    auto& hotbar = *hotbarInteractions[screen == HudScreen::Inventory ? 0 : 1];
                    for (const auto& event : events) {
                        const bool consumed = hotbar.process(event, width, height, presentation,
                            screen == HudScreen::Inventory && inventoryInteraction->dragging());
                        if (!consumed && screen == HudScreen::Inventory)
                            inventoryInteraction->process({event}, width, height, presentation, state.seconds, state.feet, state.forward, false);
                        auto shortcuts = hotbar.takeActions();
                        menuInventoryActions.insert(menuInventoryActions.end(), shortcuts.begin(), shortcuts.end());
                        if (screen == HudScreen::Inventory) {
                            auto storage = inventoryInteraction->takeActions();
                            menuInventoryActions.insert(menuInventoryActions.end(), storage.begin(), storage.end());
                        }
                    }
                    if (screen == HudScreen::Inventory)
                        inventoryInteraction->process({}, width, height, presentation, state.seconds, state.feet, state.forward);
                }
                else if (screen == HudScreen::Map) mapView->process(events, width, height, presentation, state);
                itemPreviews->bind(*screens.at(static_cast<std::size_t>(screen) - 1));
            });
            pointerEvents.clear();
            return;
        }
        commandWheel->update(state.commandWheelOpen, state.commandWheelOffset, state.signals);
        updateCompass(state.yawDegrees);
        const bool healthKnown = state.health && std::isfinite(*state.health);
        document->SetClass("health-known", healthKnown);
        float health = 0;
        if (healthKnown) {
            health = std::max(*state.health, 0.f);
            setText("health-value", percentage(100.0 * health / PlayerAttributes::defaults.health));
        } else setText("health-value", "--");
        const auto updateWidth = [&](const char* id, float value, float& previous) {
            if (!cacheGameplay || previous != value)
                elements.at(id)->SetProperty(Rml::PropertyId::Width, Rml::Property(value, Rml::Unit::DP));
            previous = value;
        };
        updateWidth("health-fill", 220.f * std::min(health / PlayerAttributes::defaults.health, 1.f), healthWidth);
        const bool staminaKnown = state.stamina && std::isfinite(*state.stamina);
        document->SetClass("stamina-known", staminaKnown);
        const float stamina = staminaKnown ? std::max(*state.stamina, 0.f) : 0;
        setText("stamina-value", staminaKnown ? percentage(100.0 * stamina) : "--");
        updateWidth("stamina-fill", 220 * std::min(stamina, 1.f), staminaWidth);
        const bool strainKnown = state.strain && std::isfinite(*state.strain);
        document->SetClass("strain-known", strainKnown);
        const float strain = strainKnown ? std::max(0.f, *state.strain) : 0;
        setText("strain-value", strainKnown ? percentage(100.0 * strain) : "--");
        updateWidth("strain-fill", 220 * strain, strainWidth);
        constexpr double damagePulseSeconds = .3;
        const double damageAge = state.seconds - state.lastDamageSeconds;
        const float damagePulse = state.lastDamageSeconds >= 0 && std::isfinite(damageAge) && damageAge >= 0 ?
            static_cast<float>(std::clamp(1 - damageAge / damagePulseSeconds, 0.0, 1.0)) : 0.f;
        document->SetClass("damaged", damagePulse > 0);
        if (!cacheGameplay || damageOpacity != damagePulse * .45f) {
            damageOpacity = damagePulse * .45f;
            elements.at("damage-feedback")->SetProperty(Rml::PropertyId::Opacity,
                Rml::Property(damageOpacity, Rml::Unit::NUMBER));
        }
        document->SetClass("selecting", state.selectionSlot >= 0 && state.selectionSlot < 10);
        if (state.selectionSlot != selectionSlot) {
            selectionSlot = state.selectionSlot;
            if (selectionSlot >= 0 && selectionSlot < 10) populateWeaponSelection(*document, inventory, selectionSlot);
        }
        const bool reloading = state.reloadRemaining > 0 && state.reloadDuration > 0;
        const double remaining = reloading ? state.reloadRemaining : state.weaponSwitchRemaining;
        const double duration = reloading ? state.reloadDuration : state.weaponSwitchDuration;
        const bool progressing = remaining > 0 && duration > 0;
        document->SetClass("switching", progressing);
        if (progressing) {
            setText("switch-label", reloading ? "RELOADING" : "SWITCHING WEAPON");
            const double progress = std::clamp(1 - remaining / duration, 0.0, 1.0);
            elements.at("switch-fill")->SetProperty(Rml::PropertyId::Width, Rml::Property(static_cast<float>(progress * 318), Rml::Unit::DP));
            std::ostringstream countdown;
            countdown << std::fixed << std::setprecision(1) << remaining << "s";
            setText("switch-countdown", countdown.str());
        }
        renderer.setMinimapPosition({state.position.x, state.position.z});
        auto& minimap = *static_cast<SatelliteMapElement*>(document->GetElementById("minimap"));
        minimap.available = hasSatelliteImage;
        minimap.cacheRoads = cacheGameplay;
        minimap.center = {state.position.x, state.position.z};
        minimap.players = state.mapPlayers; minimap.marks = state.mapMarks;
        minimap.checkpoints = state.raceCheckpoints;
        if (state.showLocalMapPlayer) minimap.players.push_back({minimap.center,state.vehicleMapHeading.value_or(state.yawDegrees),"YOU",true});
        // Coordinates remain local metres; the reference's latitude/longitude
        // cannot be inferred from a runtime position without map georeferencing.
        setText("north-coordinate", "N " + std::to_string(std::lround(-state.position.z)) + " m");
        setText("east-coordinate", "E " + std::to_string(std::lround(state.position.x)) + " m");
        setText("movement", state.movement);
        setText("mode", state.mode);
        const std::string modeClasses = state.mode == "SKILL" ? "hud-icon interact" : "hud-icon combat";
        if (elements.at("mode-icon")->GetClassNames() != modeClasses)
            elements.at("mode-icon")->SetClassNames(modeClasses);
        const auto movementClass = state.movement == "CROUCH" ? "crouch" : state.movement == "PRONE" ? "prone" :
            state.movement == "DRIVING" ? "driving" : state.movement == "PASSENGER" ? "passenger" :
            state.movement == "FREE FLY" ? "free-fly" : "stand";
        const std::string movementClasses = std::string("hud-icon ") + movementClass;
        if (elements.at("movement-icon")->GetClassNames() != movementClasses)
            elements.at("movement-icon")->SetClassNames(movementClasses);
        setText("speed", speed(state.speedMetersPerSecond));
        setText("equipment", state.equipment);
        const auto ammo = [](std::optional<int> count) {
            if (!count) return std::string("--");
            return (*count < 10 ? "0" : "") + std::to_string(*count);
        };
        setText("loaded", ammo(state.loaded));
        setText("reserve", ammo(state.reserve));
        document->SetClass("freehand", state.freehandPointer.has_value());
        if (state.freehandPointer) {
            const auto pointer = presentation.scenePointer(state.freehandPointer->x, state.freehandPointer->y, width, height);
            auto* hand = elements.at("freehand-pointer");
            hand->SetProperty(Rml::PropertyId::Left, Rml::Property(pointer.x, Rml::Unit::PX));
            hand->SetProperty(Rml::PropertyId::Top, Rml::Property(pointer.y, Rml::Unit::PX));
        }
        setText("capture", state.mouseCaptured ? "" : "CURSOR FREE");
        setText("prompt", state.prompt);
        document->SetClass("has-radio", state.carRadio.has_value() && screen == HudScreen::Gameplay);
        document->SetClass("radio-on", state.carRadio.value_or(false));
        document->SetClass("mission-active", !state.missionObjective.empty() && screen==HudScreen::Gameplay);
        setText("mission-objective", state.missionObjective);
        setText("mission-hint", state.missionHint);
        setText("replay-notice", state.replayNotice);
        document->SetClass("replay-active", !state.replayNotice.empty());
        setText("bird-warning", state.birdWarning);
        document->SetClass("bird-alert", !state.birdWarning.empty());
        if (slot != state.slot) {
            slot = state.slot;
            elements.at("weapon")->SetClassNames(equipmentIconClass(static_cast<std::size_t>(slot)));
            std::string preview;
            if (spraySlot(slot)) {
                for (const auto& [id,item]:inventory.items())
                    if (firstSpraySlot+item.sprayColor()==std::size_t(slot)) {
                        preview=itemPreviewMarkup(id);
                        break;
                    }
            }
            elements.at("weapon-icon")->SetInnerRML(preview);
        }
        renderer.render(*context, width, height, [&] {
            if (screen == HudScreen::Crafting) {
                const auto voiceEvents = voiceView->process(pointerEvents, state.mouseCaptured, width, height, presentation);
                sleepDrawer->close();
                const auto route=[&](const std::vector<HudPointerEvent>& input) {
                    auto events=navigation->process(*document,screen,input,width,height,presentation);
                    events=craftingMenu->process(state,events,width,height,presentation);
                    equipmentDrawer->process(state,events,width,height,presentation);
                    auto materialActions=craftingMenu->takeActions();
                    auto equipmentActions=equipmentDrawer->takeActions();
                    craftingActions.insert(craftingActions.end(),materialActions.begin(),materialActions.end());
                    craftingActions.insert(craftingActions.end(),equipmentActions.begin(),equipmentActions.end());
                };
                // Both drawers can emit actions. Preserve physical gesture order
                // when several clicks/moves arrive in the same render frame.
                route({});
                for (const auto& event:voiceEvents) {
                    if (event.action==HudPointerAction::Move) craftingPointer={event.x,event.y};
                    const auto previous=craftingActions.size();
                    route({event});
                    if (craftingActions.size()>previous && craftingActions.back().kind==InventoryDragActionKind::HandEndDrag)
                        craftingActions.back().releasePointer=craftingPointer;
                }
            } else {
                const auto sleepEvents=sleepDrawer->process(state,pointerEvents,width,height,presentation);
                const auto events=voiceView->process(sleepEvents,state.mouseCaptured,width,height,presentation);
                equipmentDrawer->process(state,events,width,height,presentation);
            }
            if (!skipPreviews) itemPreviews->bind(*document);
        }, [&] {
            HudBackdrop::Bounds bounds{};
            for (std::size_t i = 0; i < backdropGroups.size(); ++i)
                bounds[i] = backdropBounds(*backdropElements[i], backdropGroups[i].textOnly);
            // Use presentation time so fading also works when simulation pauses.
            const double now = Rml::GetSystemInterface()->GetElapsedTime();
            const float delta = lastBackdropTime ? static_cast<float>(std::max(0.0, now - *lastBackdropTime)) : 0.f;
            lastBackdropTime = now;
            const auto color = document->GetProperty(backdropColorProperty)->Get<Rml::Colourb>();
            backdrop->draw(bounds, width, height, delta, glm::vec3(color.red, color.green, color.blue) / 255.f,
                           recording ? &recording->backdrop : nullptr);
        });
        pointerEvents.clear();
    }
};

Hud::Hud(const std::filesystem::path& directory, PlayerInventory& inventory, const std::filesystem::path& weaponModels)
    : impl_(std::make_unique<Impl>(directory, inventory, weaponModels)) {}
Hud::~Hud() = default;
void Hud::setGameplayCaching(bool enabled) { impl_->cacheGameplay = enabled; }
void Hud::draw(const HudState& state, int width, int height, int presentationWidth, int presentationHeight, HudRecording* recording) {
    struct Reset { HudRenderInterface& renderer; ~Reset() { renderer.record(nullptr); } } reset{impl_->renderer};
    impl_->renderer.record(recording);
    impl_->draw(state, width, height, presentationWidth, presentationHeight, recording);
}
void Hud::replay(const HudRecording& state) { impl_->renderer.replay(state, impl_->backdrop.get()); }
void Hud::pointerMove(float x, float y) {
    if (!std::isfinite(x) || !std::isfinite(y)) return;
    // Preserve the pointer path: moving away and back between rendered frames
    // must still be distinguishable from a click without dragging.
    impl_->pointerEvents.push_back({HudPointerAction::Move, x, y});
}
void Hud::pointerButton(int button, bool pressed) {
    if (button == 0) impl_->pointerEvents.push_back({pressed ? HudPointerAction::Press : HudPointerAction::Release});
    else if (button == 1 && pressed) impl_->pointerEvents.push_back({HudPointerAction::RightPress});
}
void Hud::mouseWheel(float notches) {
    if (std::isfinite(notches)) impl_->pointerEvents.push_back({HudPointerAction::Wheel, std::clamp(notches, -32.f, 32.f)});
}
void Hud::cancelInventoryDrag() { cancelPointerInteraction(); }
void Hud::resetMissionInteraction() {
    if (impl_->healthView) impl_->healthView->reset();
    if (impl_->inventoryInteraction) {
        impl_->inventoryInteraction->cancel();
        impl_->inventoryInteraction->takeActions();
    }
    for (auto& interaction:impl_->hotbarInteractions) if (interaction) {
        interaction->cancel(); interaction->takeActions();
    }
    impl_->menuInventoryActions.clear(); impl_->pointerEvents.clear();
}
void Hud::shortcutKey(int slot) {
    if (slot >= 0 && slot < 10) impl_->pointerEvents.push_back({HudPointerAction::Shortcut, static_cast<float>(slot)});
}
void Hud::cancelPointerInteraction() { impl_->pointerEvents.push_back({HudPointerAction::Cancel}); }
std::optional<HudScreen> Hud::takeScreenRequest() {
    if (const auto requested = impl_->navigation->takeRequest()) return requested;
    return impl_->craftingMenu->takeScreenRequest();
}
void Hud::setSettings(const Settings& settings) {
    impl_->settings = settings;
    if (impl_->settingsView) impl_->settingsView->setSettings(settings);
}
std::optional<Settings> Hud::takeSettingsRequest() {
    return impl_->settingsView ? impl_->settingsView->takeRequest() : std::nullopt;
}
bool Hud::testingMicrophone() const {
    return impl_->screen == HudScreen::Settings && impl_->settingsView && impl_->settingsView->testingMicrophone();
}
std::vector<VoiceAction> Hud::takeVoiceActions() { return impl_->voiceView->takeActions(); }
std::optional<std::uint64_t> Hud::takeMapMarkRemoval() {
    return impl_->mapView ? impl_->mapView->takeMarkRemoval() : std::nullopt;
}
std::optional<MissionMenuAction> Hud::takeMissionMenuAction() {
    return impl_->missionMenu ? impl_->missionMenu->takeAction() : std::nullopt;
}
void Hud::missionMenuKey(MissionMenuKey key) { impl_->missionKeys.push_back(key); }
bool Hud::cancelMissionConfirmation() { return impl_->missionMenu && impl_->missionMenu->cancelConfirmation(); }
std::vector<InventoryDragAction> Hud::takeInventoryActions() {
    auto actions = std::exchange(impl_->craftingActions,{});
    auto menu = std::exchange(impl_->menuInventoryActions, {});
    actions.insert(actions.end(), menu.begin(), menu.end());
    auto equipment = impl_->equipmentDrawer->takeActions();
    actions.insert(actions.end(),equipment.begin(),equipment.end());
    if (impl_->healthView) {
        auto medical = impl_->healthView->takeActions();
        actions.insert(actions.end(), medical.begin(), medical.end());
    }
    if (impl_->inventoryInteraction) {
        auto storage = impl_->inventoryInteraction->takeActions();
        actions.insert(actions.end(), storage.begin(), storage.end());
    }
    for (auto& interaction : impl_->hotbarInteractions) if (interaction) {
        auto shortcuts = interaction->takeActions();
        actions.insert(actions.end(), shortcuts.begin(), shortcuts.end());
    }
    return actions;
}
bool Hud::inventoryDragging() const {
    if (!impl_->menuInventoryActions.empty()) return true;
    if (impl_->inventoryInteraction && impl_->inventoryInteraction->dragging()) return true;
    for (const auto& interaction : impl_->hotbarInteractions) if (interaction && interaction->pendingActions()) return true;
    return false;
}
std::optional<SleepAction> Hud::takeSleepAction() { return impl_->sleepDrawer->takeAction(); }
void Hud::refreshInventoryLayout() {
    impl_->selectionSlot = -1; // A binding edit may change the currently previewed action.
    if (impl_->inventoryInteraction) impl_->inventoryInteraction->refreshLayout();
    for (auto* page : impl_->screens)
        if (page && page->GetElementById("hotbar-slots")) populateActionHotbar(*page, impl_->inventory);
}
void Hud::setMinimap(const MinimapSource& source, unsigned int texture, MapLayers layers) {
    impl_->mapLayers = std::move(layers);
    impl_->renderer.setMinimap(source, texture);
    impl_->hasSatelliteImage = texture != 0;
    impl_->mapSource = texture ? std::optional<MinimapSource>(source) : std::nullopt;
    if (impl_->mapView) impl_->mapView->setSource(impl_->mapSource);
    if (auto* map = impl_->screens[3]) map->SetClass("has-satellite", impl_->hasSatelliteImage);
    impl_->setText("map-caption", texture ? "" : "NO MAP");
}
void Hud::setMinimapRoads(const Model& model) { impl_->renderer.setMinimapRoads(model); }
void Hud::setGroundItems(GroundItems& ground, Weapons& weapons, const CollisionWorld& collision) {
    impl_->ground = &ground; impl_->weapons = &weapons; impl_->collision = &collision;
    if (impl_->inventoryInteraction) impl_->inventoryInteraction->setGround(ground, weapons, collision);
}
} // namespace viewer
