#pragma once
#include <chrono>
#include <stdexcept>

namespace multiplayer {
inline constexpr auto reconnectWindow = std::chrono::seconds(30);
// Only loss of the local connection may leave an integrated host running.
class ConnectionLost : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};
} // namespace multiplayer
