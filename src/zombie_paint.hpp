#pragma once

#include <filesystem>
#include <vector>

namespace viewer {
struct AnimatedModel;

// Apply a matching stock skin once, after loading all geometry for this rig.
void applyZombiePaint(const std::filesystem::path& path, AnimatedModel& base,
                      std::vector<AnimatedModel>& lods, std::vector<AnimatedModel>& parts);
} // namespace viewer
