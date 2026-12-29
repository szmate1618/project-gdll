#include "item_mass.hpp"
#include "item.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace viewer {
namespace {
double density(std::string_view material) {
    if (material == "steel") return 7800;
    if (material == "cardboard" || material == "fiber") return 150;
    if (material == "plastic" || material == "polymer") return 950;
    return 650; // Wood and legacy unknown materials; relative weighting only.
}
double volume(const ItemModelPart& part) {
    if (part.shape == ItemModelShape::Box)
        return double(part.size.x) * part.size.y * part.size.z;
    const double bottomWidth = part.size.x, bottomDepth = part.size.z;
    const double topWidth = part.topSize.x, topDepth = part.topSize.y;
    return part.size.y * (2 * bottomWidth * bottomDepth + bottomWidth * topDepth +
        topWidth * bottomDepth + 2 * topWidth * topDepth) / 6;
}
}

float itemMassKg(const Item& item, int quantity) {
    const auto& inventory = item.inventory();
    if (quantity < 0 || ((inventory.stackable || inventory.liquidContainer) && quantity > inventory.maxStack))
        throw std::invalid_argument("Invalid item mass quantity");
    const double units = inventory.stackable ? double(quantity) / itemQuantityScale(inventory) : 1;
    // A soaked stack of loose cloth retains its dry weight again in water.
    // Assembled props already store their measured component masses.
    const bool wetCloth = inventory.stackable && item.hasTag("soaked_water") && item.hasTag("absorbent");
    const double mass = inventory.model.massKg * units * (wetCloth ? 2 : 1) + (inventory.liquidContainer ?
        double(item.liquidFillLitres())*inventory.liquidContainer->densityKgPerLitre : double(item.liquidFillLitres())*.9);
    if (!std::isfinite(inventory.model.massKg) || inventory.model.massKg <= 0 ||
        !std::isfinite(mass) || mass > std::numeric_limits<float>::max())
        throw std::invalid_argument("Item mass must be finite and positive");
    return static_cast<float>(mass);
}

ItemModelConfig itemStackModel(const Item& item, int quantity) {
    auto model = item.inventory().model;
    const float mass = itemMassKg(item, quantity);
    const float scale = mass / model.massKg;
    model.massKg = mass;
    for (auto& part : model.parts)
        if (part.massKg) *part.massKg *= scale;
    return model;
}

std::vector<float> itemPartMasses(const ItemModelConfig& model) {
    if (model.parts.empty() || !std::isfinite(model.massKg) || model.massKg <= 0)
        throw std::invalid_argument("Item mass requires parts and a positive total mass");
    const bool explicitMass = model.parts.front().massKg.has_value();
    double total = 0;
    std::vector<double> weights;
    weights.reserve(model.parts.size());
    for (const auto& part : model.parts) {
        if (part.massKg.has_value() != explicitMass)
            throw std::invalid_argument("Specify mass_kg for every model part or none");
        const double weight = explicitMass ? double(*part.massKg) : volume(part) * density(part.material);
        if (!std::isfinite(weight) || weight <= 0)
            throw std::invalid_argument("Model part mass must be finite and positive");
        weights.push_back(weight);
        total += weight;
    }
    if (explicitMass && std::abs(total - model.massKg) > std::max(1e-6, double(model.massKg) * 1e-4))
        throw std::invalid_argument("Model part masses must sum to model.mass_kg");
    std::vector<float> result;
    result.reserve(weights.size());
    for (const auto weight : weights)
        result.push_back(static_cast<float>(explicitMass ? weight : model.massKg * weight / total));
    return result;
}
} // namespace viewer
