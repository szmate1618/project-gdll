#pragma once
#include "report.hpp"
#include <chrono>
#include <deque>
#include <future>
#include <optional>

namespace multiplayer::diagnostics {
// Owned by an admitted peer. Incomplete transfers die with the connection.
struct Inbox {
    Assembly incoming;
    std::chrono::steady_clock::time_point next{};
};
class Receiver {
public:
    Receiver(fs::path directory, int days);
    void receive(Inbox& inbox, std::uint32_t connection, std::string_view packet);
    struct Receipt { std::uint32_t connection; std::string id; };
    std::optional<Receipt> poll();
private:
    struct Job { Receipt receipt; std::string bytes; };
    fs::path directory_;
    int days_;
    std::deque<Job> jobs_;
    std::future<Receipt> saving_;
    std::chrono::steady_clock::time_point maintenance_{};
};
} // namespace multiplayer::diagnostics
