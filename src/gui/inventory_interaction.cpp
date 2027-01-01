#include "inventory_interaction.hpp"
#include "hud.hpp"
#include "inventory_view.hpp"
#include "action_hotbar.hpp"
#include "item_previews.hpp"
#include "presentation_viewport.hpp"
#include <RmlUi/Core.h>
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <utility>

namespace viewer {
namespace {
// The wheel rotates a held item. Let the player reach off-screen equipment
// by pausing over the panel's heading or footer without moving a target cell.
void scrollBodyStorage(Rml::ElementDocument& document, float x, float y, double elapsed) {
    auto* slots = document.GetElementById("body-storage-slots");
    if (slots->GetScrollHeight() <= slots->GetClientHeight()) return;
    const auto origin = slots->GetAbsoluteOffset(Rml::BoxArea::Content);
    if (x < origin.x || x >= origin.x + slots->GetClientWidth()) return;
    const auto scale = document.GetContext()->GetDensityIndependentPixelRatio();
    const float top = origin.y, bottom = top + slots->GetClientHeight();
    // RmlUi rounds the scroll position to integer pixels on each update.
    const float step = std::max(1.f, 320 * scale * float(std::min(elapsed, .1)));
    if (y >= top - 32 * scale && y < top) slots->SetScrollTop(slots->GetScrollTop() - step);
    if (y >= bottom && y < bottom + 32 * scale) slots->SetScrollTop(slots->GetScrollTop() + step);
}
} // namespace

InventoryInteraction::InventoryInteraction(Rml::ElementDocument& document, PlayerInventory& inventory)
    : document_(document), inventory_(inventory), drag_(inventory_) {
    auto element = document_.CreateElement("div");
    element->SetClassNames("inventory-ghost");
    ghost_ = document_.AppendChild(std::move(element));
    ghost_->SetProperty("display", "none");
    auto progress = document_.CreateElement("div");
    progress->SetClassNames("inventory-placement-progress");
    progress->SetInnerRML("<div class='placement-track'><div class='placement-fill'></div></div><div class='placement-label'></div>");
    progress_ = document_.AppendChild(std::move(progress));
    progressFill_ = progress_->GetChild(0)->GetChild(0);
    progressLabel_ = progress_->GetChild(1);
    progress_->SetProperty("display", "none");
    refresh();
}
InventoryInteraction::Hit InventoryInteraction::hit() const {
    Hit result;
    auto* element = document_.GetContext()->GetElementAtPoint({x_, y_}, ghost_);
    for (; element && element != &document_; element = element->GetParentNode()) {
        const int shortcut = element->GetAttribute<int>("data-shortcut", -1);
        if (shortcut >= 0) { result.shortcut = shortcut; return result; }
        if (!result.item) result.item = parseItemId(element->GetAttribute<Rml::String>("data-item", ""));
        if (!result.ground) result.ground = element->GetAttribute<unsigned long long>("data-ground", 0);
        const auto reference = element->GetAttribute<Rml::String>("data-storage", "");
        if (reference.empty()) continue;
        const auto found = drag_.layout().find(reference);
        if (reference != "ground" && found == drag_.layout().end()) break;
        const auto& grid = reference == "ground" ? groundLayout_.grid : found->second.grid;
        const auto offset = element->GetAbsoluteOffset(Rml::BoxArea::Content);
        const auto size = element->GetBox().GetSize(Rml::BoxArea::Content);
        result.storage = reference;
        result.grid = element;
        result.left = offset.x; result.top = offset.y;
        result.cellWidth = size.x / grid.width;
        result.cellHeight = size.y / grid.height;
        if (result.cellWidth <= 0 || result.cellHeight <= 0) return {};
        result.x = static_cast<int>(std::floor((x_ - offset.x) / result.cellWidth));
        result.y = static_cast<int>(std::floor((y_ - offset.y) / result.cellHeight));
        return result;
    }
    return {};
}
bool InventoryInteraction::assignShortcut(int slot) {
    if (!drag_.canAssignShortcut()) return false;
    const auto item = drag_.held()->item;
    cancel(); // Restore the original footprint and rotation before editing the binding.
    if (!inventory_.assignShortcut(slot, item)) return false;
    actions_.push_back({InventoryDragActionKind::AssignShortcut, item, "", slot});
    refresh();
    return true;
}
void InventoryInteraction::refresh() {
    destinationGrid_ = nullptr;
    populateInventory(document_, inventory_);
    displayedItemCount_ = inventory_.items().size();
    if (drag_.pending()) {
        // A reload may replace an item with a frame while the placement
        // timer is running. Keep the ghost anchored to the rebuilt grid.
        Rml::ElementList grids;
        document_.GetElementsByClassName(grids, "storage-grid");
        for (auto* grid : grids)
            if (grid->GetAttribute<Rml::String>("data-storage", "") == drag_.pending()->destination.storage) {
                destinationGrid_ = grid;
                break;
            }
    }
    populateActionHotbar(document_, inventory_);
    details();
    document_.UpdateDocument();
}
std::vector<InventoryDragAction> InventoryInteraction::takeActions() {
    return std::exchange(actions_, {});
}
void InventoryInteraction::refreshLayout() {
    if (!drag_.held()) refresh();
}
void InventoryInteraction::setGround(GroundItems& ground, Weapons& weapons, const CollisionWorld& collision) {
    if (ground_ == &ground && weapons_ == &weapons && collision_ == &collision) return;
    ground_ = &ground; weapons_ = &weapons; collision_ = &collision;
    groundSignature_.clear();
}
void InventoryInteraction::refreshGround(glm::vec3 feet) {
    nearby_ = ground_ ? ground_->nearby(feet) : std::vector<GroundItem>{};
    std::string signature = "ground";
    for (const auto& item : nearby_) signature += "/" + std::to_string(item.id) + ":" + std::to_string(item.quantity);
    if (signature != groundSignature_) {
        groundLayout_ = populateGroundInventory(document_, nearby_);
        groundSignature_ = signature;
        document_.UpdateDocument();
    }
}
void InventoryInteraction::details() {
    const auto hovered = hit();
    describeBodySlot(document_, inventory_, hovered.storage);
    if (drag_.held()) {
        populateInventoryDetails(document_, inventory_, drag_.held()->item, nullptr, weapons_);
        return;
    }
    if (groundHeld_) {
        populateInventoryDetails(document_, inventory_, 0, &*groundHeld_, weapons_, groundRotation_);
        return;
    }
    const auto found = std::find_if(nearby_.begin(), nearby_.end(), [&](const auto& entry) { return entry.id == hovered.ground; });
    populateInventoryDetails(document_, inventory_, hovered.item, found == nearby_.end() ? nullptr : &*found, weapons_);
}
const char* InventoryInteraction::groundBlockReason(const HudState& state, const Hit& hovered) const {
    // Clicking the ground again just cancels a ground selection.
    const bool transfer = groundHeld_ ? hovered.storage != "ground" : hovered.storage == "ground";
    if (!transfer || hovered.storage.empty()) return nullptr;
    // Multiplayer replicates weapon timers separately from the inventory's magazines.
    if (state.reloadRemaining > 0) return "Wait for the reload to finish";
    if (state.weaponSwitchRemaining > 0) return "Wait for the weapon switch to finish";
    return nullptr;
}
bool InventoryInteraction::canTake(const Hit& hovered) const {
    if (!groundHeld_ || hovered.storage.empty() || hovered.storage == "ground") return false;
    if (groundHeld_->weapon && inventory_.owns(groundHeld_->item.id())) return false;
    if (std::none_of(nearby_.begin(),nearby_.end(),[&](const auto& item) { return item.id == groundHeld_->id; })) return false;
    const auto& container = inventory_.layout().at(hovered.storage);
    const auto rectangle = inventoryRectangle(groundHeld_->item,
        {hovered.storage, hovered.x - anchorX_, hovered.y - anchorY_, groundRotation_});
    return inventoryItemAllowed(container.grid, groundHeld_->item) && inventoryRectangleFits(container.grid, rectangle) &&
        std::none_of(container.items.begin(), container.items.end(), [&](const auto& other) { return inventoryRectanglesOverlap(rectangle, other); });
}
void InventoryInteraction::rotate(int turns) {
    if (groundHeld_) {
        const auto rectangle = inventoryRectangle(groundHeld_->item, {"",0,0,groundRotation_});
        const int oldX = anchorX_, oldY = anchorY_;
        if (turns > 0) { anchorX_ = rectangle.height - 1 - oldY; anchorY_ = oldX; }
        else { anchorX_ = oldY; anchorY_ = rectangle.width - 1 - oldX; }
        groundRotation_ = (groundRotation_ + turns * 90 + 360) % 360;
        return;
    }
    if (!drag_.held() || drag_.pending()) return;
    const auto& held = *drag_.held();
    const auto rectangle = inventoryRectangle(inventory_.layoutItem(held.item), {"", 0, 0, held.rotation});
    const int oldX = anchorX_, oldY = anchorY_;
    if (turns > 0) { anchorX_ = rectangle.height - 1 - oldY; anchorY_ = oldX; }
    else { anchorX_ = oldY; anchorY_ = rectangle.width - 1 - oldX; }
    drag_.rotate(turns);
    actions_.push_back({InventoryDragActionKind::Rotate, held.item, "", 0, 0, turns});
    details();
}
void InventoryInteraction::ghost(const HudState& state) {
    progress_->SetProperty("display", "none");
    const auto hint = [&](const char* text) {
        auto* help = document_.GetElementById("inventory-help");
        if (help->GetInnerRML() != text) help->SetInnerRML(text);
    };
    const auto hovered = hit();
    const auto* blocked = groundBlockReason(state, hovered);
    if (!drag_.held() && !groundHeld_) {
        ghost_->SetProperty("display", "none");
        hint(blocked && hovered.ground ? blocked : "Click to move · Scroll to rotate · Right-click to cancel");
        return;
    }
    const auto held = groundHeld_ ? HeldInventoryItem{groundHeld_->item.id(), groundRotation_} : *drag_.held();
    const bool placeholder = !groundHeld_ && inventory_.placeholders().count(held.item);
    InventoryDropCheck check;
    float left = x_ - anchorX_ * cellWidth_, top = y_ - anchorY_ * cellHeight_;
    if (drag_.pending() && destinationGrid_) {
        const auto& pending = *drag_.pending();
        const auto offset = destinationGrid_->GetAbsoluteOffset(Rml::BoxArea::Content);
        const auto size = destinationGrid_->GetBox().GetSize(Rml::BoxArea::Content);
        const auto& grid = inventory_.layout().at(pending.destination.storage).grid;
        cellWidth_ = size.x / grid.width; cellHeight_ = size.y / grid.height;
        left = offset.x + pending.destination.x * cellWidth_;
        top = offset.y + pending.destination.y * cellHeight_;
        check = pending.result;
    } else if (hovered.shortcut >= 0 && drag_.canAssignShortcut()) {
        check.result = InventoryDrop::Free;
    } else if (!hovered.storage.empty()) {
        cellWidth_ = hovered.cellWidth; cellHeight_ = hovered.cellHeight;
        left = hovered.left + (hovered.x - anchorX_) * cellWidth_;
        top = hovered.top + (hovered.y - anchorY_) * cellHeight_;
        if (blocked) check.result = InventoryDrop::Rejected;
        else if (groundHeld_) check.result = canTake(hovered) || hovered.storage == "ground" ? InventoryDrop::Free : InventoryDrop::Rejected;
        else if (hovered.storage == "ground") check.result = ground_ && drag_.canRelease() ? InventoryDrop::Free : InventoryDrop::Rejected;
        else check = drag_.preview(hovered.storage, hovered.x - anchorX_, hovered.y - anchorY_);
    }
    // Mirror the same drop check in text so color is never the only cue.
    if (drag_.pending()) hint(placeholder ? "Placing empty frame · Right-click to cancel" : "Placing item · Right-click to cancel");
    else if (placeholder && check.result == InventoryDrop::Free) hint("Consumed · Click to finish the move");
    else if (placeholder && check.result == InventoryDrop::Swap) hint("Consumed · Click to swap the empty frame");
    else if (placeholder) hint("Consumed · Place in storage or right-click to cancel");
    else if (hovered.shortcut >= 0 && check.result == InventoryDrop::Free) hint("Assign to shortcut");
    else if (hovered.storage.empty()) hint("Choose a destination · Right-click to cancel");
    else if (blocked) hint(blocked);
    else if (check.result == InventoryDrop::Rejected) hint("Cannot place here · Scroll to rotate");
    else if (check.result == InventoryDrop::Swap) hint("Click to swap items");
    else if (check.result == InventoryDrop::Merge) hint("Click to merge stacks");
    else if (hovered.storage == "ground") hint(groundHeld_ ? "Click to leave on ground" : "Click to drop on ground");
    else hint("Click to place · Scroll to rotate");
    const auto& item = groundHeld_ ? groundHeld_->item : inventory_.layoutItem(held.item);
    const auto rectangle = inventoryRectangle(item, {"", 0, 0, held.rotation});
    ghost_->SetProperty("display", "block");
    ghost_->SetClass("valid", check.result == InventoryDrop::Free || check.result == InventoryDrop::Merge);
    ghost_->SetClass("swap", check.result == InventoryDrop::Swap);
    ghost_->SetClass("placing", bool(drag_.pending()));
    ghost_->SetClass("placeholder", placeholder);
    for (const auto& property : {std::pair{Rml::PropertyId::Left, left}, {Rml::PropertyId::Top, top},
            {Rml::PropertyId::Width, rectangle.width * cellWidth_}, {Rml::PropertyId::Height, rectangle.height * cellHeight_}})
        ghost_->SetProperty(property.first, Rml::Property(property.second, Rml::Unit::PX));
    const auto markup = placeholder ? "" : itemPreviewMarkup(groundHeld_ ? groundHeld_->id : held.item,held.rotation,bool(groundHeld_)) +
        (item.inventory().stackable ? "<span class='storage-item-quantity'>" +
            (item.inventory().quantityUnit == "m" ? std::string("m") :
                formatItemQuantity(item.inventory(), groundHeld_ ? groundHeld_->quantity : inventory_.quantity(held.item))) + "</span>" : "");
    if (ghostMarkup_ != markup) { ghostMarkup_ = markup; ghost_->SetInnerRML(markup); }
    if (drag_.pending()) {
        const float scale = document_.GetContext()->GetDensityIndependentPixelRatio();
        const auto dimensions = document_.GetContext()->GetDimensions();
        const float width = 132 * scale, height = 30 * scale;
        const float barLeft = std::clamp(left, 0.f, std::max(0.f, dimensions.x - width));
        const float below = top + rectangle.height * cellHeight_ + 5 * scale;
        const float barTop = below + height <= dimensions.y ? below : std::max(0.f, top - height - 5 * scale);
        progress_->SetProperty("display", "block");
        progress_->SetProperty(Rml::PropertyId::Left, Rml::Property(barLeft, Rml::Unit::PX));
        progress_->SetProperty(Rml::PropertyId::Top, Rml::Property(barTop, Rml::Unit::PX));
        progressFill_->SetProperty(Rml::PropertyId::Width, Rml::Property(float(drag_.pending()->progress() * 100), Rml::Unit::PERCENT));
        std::ostringstream label;
        label << "PLACING / " << std::fixed << std::setprecision(1)
              << std::max(0.0, drag_.pending()->durationSeconds - drag_.pending()->elapsedSeconds) << "s";
        progressLabel_->SetInnerRML(label.str());
    }
}
void InventoryInteraction::close() {
    // A swap still needs the player to place the displaced item. Other
    // confirmed drops have everything they need to finish off screen.
    if (!drag_.pending() || drag_.pending()->result.result == InventoryDrop::Swap) cancel();
}
double InventoryInteraction::elapsedSinceUpdate(double seconds) {
    if (!std::isfinite(seconds)) return 0;
    const auto previous = std::exchange(lastSeconds_, seconds);
    return previous && seconds >= *previous ? seconds - *previous : 0;
}
void InventoryInteraction::advanceHidden(double seconds) {
    if (drag_.pending() && drag_.advance(elapsedSinceUpdate(seconds))) {
        refresh();
        ghost_->SetProperty("display", "none");
        progress_->SetProperty("display", "none");
    }
}
void InventoryInteraction::cancel() {
    const bool changed = bool(drag_.held());
    if (changed) actions_.push_back({InventoryDragActionKind::Cancel, drag_.held()->item, "", 0, 0, 0});
    drag_.cancel();
    wheel_ = 0;
    groundHeld_.reset();
    if (changed) refresh();
    ghost_->SetProperty("display", "none");
    progress_->SetProperty("display", "none");
}
void InventoryInteraction::process(const HudState& state, const std::vector<HudPointerEvent>& events, int width, int height,
    const PresentationViewport& presentation, bool advanceTime) {
    const double elapsed = advanceTime ? elapsedSinceUpdate(state.seconds) : 0;
    refreshGround(state.feet);
    if (displayedItemCount_ != inventory_.items().size()) refresh();
    refreshInventoryQuantities(document_, inventory_, weapons_);
    bool advancePending = bool(drag_.pending());
    const auto updatePointer = [&] {
        const auto point = presentation.scenePointer(normalizedX_, normalizedY_, width, height);
        x_ = point.x; y_ = point.y;
    };
    updatePointer();
    for (const auto& event : events) {
        switch (event.action) {
        case HudPointerAction::Shortcut:
            assignShortcut(static_cast<int>(event.x));
            break;
        case HudPointerAction::Move:
            normalizedX_ = event.x; normalizedY_ = event.y;
            updatePointer();
            break;
        case HudPointerAction::RightPress:
        case HudPointerAction::Cancel: cancel(); advancePending = false; break;
        case HudPointerAction::Wheel:
            if ((drag_.held() || groundHeld_) && !drag_.pending()) {
                wheel_ += event.x;
                while (std::abs(wheel_) >= 1) {
                    const int turn = wheel_ > 0 ? 1 : -1;
                    rotate(turn); wheel_ -= turn;
                }
            } else {
                // Keep the placement preview attached to a visible destination.
                if (drag_.pending() && document_.GetElementById("body-storage-slots")->IsPointWithinElement({x_, y_})) break;
                document_.GetContext()->ProcessMouseMove(static_cast<int>(x_), static_cast<int>(y_), 0);
                document_.GetContext()->ProcessMouseWheel(-event.x, 0);
            }
            break;
        case HudPointerAction::Press: {
            if (drag_.pending()) break;
            const auto hovered = hit();
            if (hovered.shortcut >= 0) { assignShortcut(hovered.shortcut); break; }
            if (groundBlockReason(state, hovered)) break;
            if (groundHeld_) {
                if (hovered.storage == "ground") groundHeld_.reset();
                else if (canTake(hovered) && ground_->take(groundHeld_->id, inventory_, *weapons_,
                    {hovered.storage, hovered.x - anchorX_, hovered.y - anchorY_, groundRotation_}, state.feet)) {
                    actions_.push_back({InventoryDragActionKind::TakeGround, 0, hovered.storage,
                        hovered.x - anchorX_, hovered.y - anchorY_, groundRotation_ / 90, groundHeld_->id});
                    groundHeld_.reset();
                    refresh(); refreshGround(state.feet);
                }
            } else if (drag_.held()) {
                const auto item = drag_.held()->item;
                if (hovered.storage == "ground") {
                    if (ground_ && ground_->drop(inventory_, drag_, *weapons_, state.feet, state.forward, *collision_)) {
                        actions_.push_back({InventoryDragActionKind::DropGround, item, "", 0, 0, 0});
                        refresh(); refreshGround(state.feet);
                    }
                } else {
                    const auto check = drag_.drop(hovered.storage, hovered.x - anchorX_, hovered.y - anchorY_);
                    if (check.result != InventoryDrop::Rejected) {
                        actions_.push_back(InventoryDragAction::drop(item, hovered.storage, hovered.x - anchorX_, hovered.y - anchorY_, check));
                        if (drag_.pending()) {
                            destinationGrid_ = hovered.grid;
                            if (std::isfinite(state.seconds)) lastSeconds_ = state.seconds;
                        }
                        else if (drag_.held()) anchorX_ = anchorY_ = 0;
                        wheel_ = 0;
                        if (!drag_.pending()) refresh();
                    }
                }
            } else if (hovered.ground) {
                const auto found = std::find_if(nearby_.begin(), nearby_.end(), [&](const auto& entry) { return entry.id == hovered.ground; });
                if (found != nearby_.end() && !ground_->pending(found->id)) {
                    groundHeld_ = *found; groundRotation_ = 0;
                    const auto rectangle = std::find_if(groundLayout_.items.begin(), groundLayout_.items.end(), [&](const auto& entry) { return entry.item == hovered.ground; });
                    anchorX_ = hovered.x - rectangle->x; anchorY_ = hovered.y - rectangle->y;
                    cellWidth_ = hovered.cellWidth; cellHeight_ = hovered.cellHeight; wheel_ = 0;
                }
            } else if (hovered.item) {
                const auto placement = inventory_.placements().at(hovered.item);
                anchorX_ = hovered.x - placement.x; anchorY_ = hovered.y - placement.y;
                cellWidth_ = hovered.cellWidth; cellHeight_ = hovered.cellHeight;
                wheel_ = 0;
                if (drag_.pickUp(hovered.item)) {
                    actions_.push_back({InventoryDragActionKind::PickUp, hovered.item, "", 0, 0, 0});
                    refresh();
                }
            }
            break;
        }
        case HudPointerAction::Release:
            if (const auto hovered = hit(); hovered.shortcut >= 0) assignShortcut(hovered.shortcut);
            break; // Storage transfers continue to follow the cursor between clicks.
        }
    }
    if (elapsed > 0 && !drag_.pending() && (drag_.held() || groundHeld_))
        scrollBodyStorage(document_, x_, y_, elapsed);
    if (advancePending && drag_.advance(elapsed)) {
        if (drag_.held()) anchorX_ = anchorY_ = 0;
        refresh();
    }
    details();
    ghost(state);
}
} // namespace viewer
