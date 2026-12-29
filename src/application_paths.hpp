#pragma once
#include <filesystem>
namespace viewer {
const std::filesystem::path& executableDirectory();
// Installed games read storage beside the executable. Development builds use the checkout.
const std::filesystem::path& applicationResourceRoot();
// Resolving install/build-local user storage does not create it.
std::filesystem::path userDataDirectory();
}
