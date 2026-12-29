#pragma once
#include "item_model.hpp"
#include "chop_geometry.hpp"
#include <filesystem>
#include <toml++/toml.hpp>

namespace viewer {
ItemModelConfig readItemModelConfig(const toml::table& descriptor, const std::filesystem::path& file);
// Catalog descriptors and saved assemblies share the same part-local syntax.
void readMeleeColliders(const toml::table& entry, ItemModelPart& part, const std::filesystem::path& file);
ChopGeometry readChopGeometry(const toml::table& model, const ItemModelConfig& config,
                              const std::filesystem::path& file);
}
