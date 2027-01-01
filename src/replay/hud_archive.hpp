#pragma once
#include "history.hpp"

namespace viewer::replay {
// The clip owns all resources until the worker joins on the GL thread.
void writeHudArchive(const std::filesystem::path& path, Format format,
                     const std::vector<std::shared_ptr<const Overlay>>& frames);
} // namespace viewer::replay
