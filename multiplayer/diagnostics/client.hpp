#pragma once
#include "outbox.hpp"
#include <fstream>
#include <optional>

namespace viewer { struct Settings; struct FrameInterval; struct GpuInterval; }
namespace multiplayer::diagnostics {
struct Selection {
    std::array<bool, Count> include{true, true, false, false, false};
    bool previous = false;
    std::string comment;
};
struct Launch {
    fs::path log, dump;
    std::string build, label;
    std::uint32_t protocol = 0;
};
class Client {
public:
    Client(const fs::path& directory, const fs::path& handler, bool enabled);
    ~Client();
    bool capturing() const { return capturing_; }
    const std::optional<Launch>& previous() const { return previous_; }
    // Callers supply fixed event names and numbers only. Never copy console output.
    void record(const std::string& event);
    // Included with diagnostic logs. Keep automatic network reports event-only.
    void performance(const viewer::FrameInterval& cpu, const viewer::GpuInterval& gpu,
                     std::optional<double> serverMs);
    void welcome(const std::string& address);
    void failure(const std::string& event, double seconds, const Outbox::Send& send);
    Report snapshot(const Selection& selection, const viewer::Settings& settings) const;
    Outbox outbox;
private:
    Launch current_;
    std::optional<Launch> previous_;
    std::ofstream log_;
    std::size_t written_ = 0;
    std::string recent_;
    bool capturing_ = false, failed_ = false;
};

std::string gameSettings(const viewer::Settings& settings);
std::string systemInformation();
std::string hardwareInformation();
std::string rejectedMessage(std::size_t type, std::string_view error);
} // namespace multiplayer::diagnostics
