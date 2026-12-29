#pragma once

#include <array>
#include <stdexcept>
#include <string_view>

namespace viewer {
enum class OpenGLVersion { Auto, GL33, GL43 };
inline constexpr std::array<std::string_view, 3> openGLVersionNames{"auto", "3.3", "4.3"};
inline OpenGLVersion parseOpenGLVersion(std::string_view value) {
    for (std::size_t i = 0; i < openGLVersionNames.size(); ++i)
        if (value == openGLVersionNames[i]) return static_cast<OpenGLVersion>(i);
    throw std::invalid_argument("OpenGL version must be auto, 3.3 or 4.3");
}
}
