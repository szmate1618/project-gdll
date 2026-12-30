#include "client.hpp"
#include "crash_capture.hpp"
#include "frame_timing.hpp"
#include "protocol.hpp"
#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <locale>
#include <sstream>
#include <vector>

namespace multiplayer::diagnostics {
namespace {
std::string launchName(std::string id) {
    auto name = utc(std::time(nullptr)).substr(0, 19);
    std::replace(name.begin(), name.end(), 'T', '_');
    std::replace(name.begin(), name.end(), ':', '-');
    return name + "_" + id + ".log";
}
void findPrevious(const fs::path& logs, const Capture& dumps, std::optional<Launch>& previous) {
    std::vector<fs::directory_entry> entries;
    for (const auto& entry : fs::directory_iterator(logs)) {
        const auto stem = entry.path().stem().string();
        if (fs::is_regular_file(entry.symlink_status()) && entry.path().extension() == ".log" &&
            stem.size() == 20 + idLength && validId(stem.substr(20))) entries.push_back(entry);
    }
    std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
        return a.last_write_time() > b.last_write_time();
    });
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        if (i >= 4) { fs::remove(entry); continue; }
        if (previous || fs::file_time_type::clock::now() - entry.last_write_time() > std::chrono::hours(24 * localDays)) continue;
        const auto stem = entry.path().stem().string();
        const auto dump = dumps.retained.find(stem.substr(20));
        Launch launch;
        launch.log = entry.path();
        std::ifstream in(launch.log, std::ios::binary);
        std::string stamp, start;
        if (!(in >> stamp >> start >> launch.build >> launch.protocol) || start != "start") continue;
        if (dump != dumps.retained.end() && fs::is_regular_file(fs::symlink_status(dump->second)) &&
            fs::file_size(dump->second) <= maxDump && fs::file_size(dump->second) >= 32) {
            std::ifstream file(dump->second, std::ios::binary);
            char signature[4]{};
            if (file.read(signature, 4) && std::string_view(signature, 4) == "MDMP") launch.dump = dump->second;
        }
        if (launch.dump.empty()) {
            in.seekg(-6, std::ios::end);
            std::string last;
            if (std::getline(in, last) && last == "clean") continue;
        }
        launch.label = stamp;
        previous = std::move(launch);
    }
}
} // namespace

std::string rejectedMessage(std::size_t type, std::string_view error) {
    // Exceptions may contain peer text, device names, paths or credentials.
    // Only the literal local failure labels below are safe to share.
    const auto suffix = " message_type=" + std::to_string(type);
    for (const auto* label : {"Unexpected server message", "Server omitted local player state",
            "Unexpected player reconnect identity", "Unknown spray can", "Bird frame before welcome",
            "Invalid authoritative ammo IDs", "Invalid authoritative ammo quantity",
            "Invalid authoritative inventory", "Server equipped an unavailable weapon",
            "Invalid server command acknowledgement", "Zombie setup does not match session assets",
            "Invalid zombie update batch", "Corpse pose does not match session assets"})
        if (error == label) return label + suffix;
    return "failed to process server update" + suffix;
}

Client::Client(const fs::path& directory, const fs::path& handler, bool enabled) : outbox(directory) {
    current_.build = GD_BUILD_ID;
    current_.protocol = protocolVersion;
    try {
        privateDirectory(directory);
        const auto id = newId();
        Capture capture;
        try { capture = startCapture(directory / "crashpad", handler, id, current_.build, enabled); }
        catch (const std::exception&) {}
        capturing_ = capture.started;
        const auto logs = directory / "logs";
        privateDirectory(logs);
        try { findPrevious(logs, capture, previous_); }
        catch (const std::exception&) { std::cerr << "Previous diagnostic session unavailable\n"; }
        current_.log = logs / launchName(id);
        log_.open(current_.log, std::ios::binary);
        record("start " + current_.build + " " + std::to_string(protocolVersion));
        record(!enabled ? "capture disabled" : capturing_ ? "capture ready" : "capture unavailable");
    } catch (const std::exception&) {
        std::cerr << "Local diagnostic storage unavailable\n";
    }
    if (enabled && !capturing_) std::cerr << "Crashpad unavailable. Continuing without crash dumps.\n";
}
Client::~Client() {
    try { record("exit clean"); } catch (...) {}
}
void Client::record(const std::string& event) {
    const auto line = utc(std::time(nullptr)) + " " + event + "\n";
    recent_ += line;
    if (recent_.size() > 7168) recent_.erase(0, recent_.find('\n', recent_.size() - 7168) + 1);
    if (!log_ || written_ + line.size() + (event == "exit clean" ? 0 : 64) > maxLog) return;
    log_ << line << std::flush;
    written_ += line.size();
}
void Client::performance(const viewer::FrameInterval& cpu, const viewer::GpuInterval& gpu,
                         std::optional<double> serverMs) {
    // Once per title interval. Flush for a later interrupted-launch report,
    // reserving the last MiB for events and the clean exit marker.
    constexpr auto limit = maxLog - 1024 * 1024;
    if (!log_ || !cpu.frames || written_ >= limit) return;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << utc(std::time(nullptr)) << " perf" << std::fixed << std::setprecision(2)
        << " frames=" << cpu.frames << " fps=" << cpu.fps()
        << " cpu_sim_ms=" << cpu.simulation/cpu.frames << " cpu_render_ms=" << cpu.render/cpu.frames
        << " present_ms=" << cpu.presentation/cpu.frames << " gpu_samples=" << gpu.samples;
    if (const auto mean = gpu.average()) out << " gpu_ms=" << *mean << " gpu_max_ms=" << gpu.peak;
    else out << " gpu_ms=na";
    if (serverMs) out << " server_ms_per_tick=" << *serverMs;
    const auto& worst = cpu.worst;
    out << " worst_frame=" << worst.frame << " worst_ms=" << worst.duration
        << " sim=" << worst.simulation << " prep=" << worst.preparation << " render=" << worst.render
        << " queue=" << worst.queue << " present=" << worst.presentation << '\n';
    const auto line = out.str();
    if (written_ + line.size() > limit) return;
    log_ << line << std::flush;
    written_ += line.size();
}
void Client::welcome(const std::string& address) {
    outbox.connect(address);
    recent_.clear();
    failed_ = false;
    record("welcome");
}
void Client::failure(const std::string& event, double seconds, const Outbox::Send& send) {
    if (failed_) return;
    failed_ = true;
    record(event);
    if (!outbox.automatic()) return;
    try {
        Report r;
        r.id = newId();
        r.build = current_.build;
        r.protocol = current_.protocol;
        r.created = std::uint32_t(std::time(nullptr));
        r.automatic = true;
        r.files[Log] = recent_;
        outbox.enqueue(r);
        outbox.pump(seconds, send);
    } catch (const std::exception&) { record("could not queue failure report"); }
}
Report Client::snapshot(const Selection& selection, const viewer::Settings& settings) const {
    const auto& launch = selection.previous ? previous_.value() : current_;
    Report r;
    r.id = newId();
    r.build = launch.build;
    r.protocol = launch.protocol;
    r.created = std::uint32_t(std::time(nullptr));
    r.comment = selection.comment;
    if (selection.include[Log]) r.files[Log] = launch.log.empty() ? recent_ : readFile(launch.log, maxLog);
    if (selection.include[Settings]) r.files[Settings] = gameSettings(settings);
    if (selection.include[System]) r.files[System] = systemInformation();
    if (selection.include[Hardware]) r.files[Hardware] = hardwareInformation();
    if (selection.include[Dump]) r.files[Dump] = readFile(launch.dump, maxDump);
    return r;
}
} // namespace multiplayer::diagnostics
