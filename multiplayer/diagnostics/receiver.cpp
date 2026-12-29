#include "receiver.hpp"
#include <algorithm>
#include <iostream>

namespace multiplayer::diagnostics {
namespace {
bool dayFolder(const fs::directory_entry& entry) {
    const auto name = entry.path().filename().string();
    return fs::is_directory(entry.symlink_status()) && name.size() == 10 && name[4] == '-' && name[7] == '-' &&
        name.find_first_not_of("0123456789-") == std::string::npos;
}
// Delete only files owned by this receiver, even under a custom root.
void discard(const fs::path& path) {
    std::error_code ec;
    for (auto name : names) fs::remove(path / name, ec);
    fs::remove(path / "manifest.json", ec);
    fs::remove(path, ec);
}
void store(const fs::path& root, int days, const std::string& id, const std::string& bytes) {
    const auto now = std::time(nullptr);
    const auto today = utc(now).substr(0, 10);
    const auto oldest = utc(now - std::time_t(days) * 86400).substr(0, 10);
    if (!fs::exists(root)) {
        if (id.empty()) return;
        privateDirectory(root);
    }
    if (!fs::is_directory(fs::symlink_status(root))) throw std::runtime_error("Invalid report root");
    std::uintmax_t used = 0;
    std::size_t count = 0;
    bool duplicate = false;
    for (const auto& day : fs::directory_iterator(root)) {
        if (!dayFolder(day)) continue;
        const bool expired = day.path().filename().string() <= oldest;
        for (const auto& entry : fs::directory_iterator(day)) {
            const auto key = entry.path().filename().string();
            if (!fs::is_directory(entry.symlink_status())) continue;
            if (key.size() == idLength + 5 && key.substr(idLength) == ".part" && validId(key.substr(0, idLength))) {
                if (expired) discard(entry.path());
                continue;
            }
            if (!validId(key) || !fs::is_regular_file(fs::symlink_status(entry.path() / "manifest.json"))) continue;
            if (expired) { discard(entry.path()); continue; }
            if (key == id) duplicate = true;
            ++count;
            for (const auto& file : fs::directory_iterator(entry))
                if (fs::is_regular_file(file.symlink_status())) used += file.file_size();
        }
        if (expired && fs::is_empty(day)) fs::remove(day);
    }
    if (id.empty() || duplicate) return;
    if (count >= 2048 || used + bytes.size() + 8192 > 1024ull * 1024 * 1024)
        throw std::runtime_error("Report capacity reached");
    const auto report = Report::decode(bytes);
    if (report.id != id) throw std::runtime_error("Report identity mismatch");
    const auto day = root / today;
    privateDirectory(day);
    const auto staging = day / (id + ".part");
    if (fs::is_directory(fs::symlink_status(staging))) discard(staging);
    if (!fs::create_directory(staging)) throw std::runtime_error("Report staging failed");
    try {
        for (int i = 0; i < Count; ++i)
            if (!report.files[i].empty()) writeFile(staging / names[i], report.files[i]);
        writeFile(staging / "manifest.json", report.manifest());
        fs::rename(staging, day / id);
        std::cout << "Received diagnostic report " << id << std::endl;
    } catch (...) {
        discard(staging);
        throw;
    }
}
} // namespace
Receiver::Receiver(fs::path directory, int days) : directory_(std::move(directory)), days_(days) {}
void Receiver::receive(Inbox& inbox, std::uint32_t connection, std::string_view packet) {
    const auto now = std::chrono::steady_clock::now();
    if (now < inbox.next) return;
    try {
        if (!inbox.incoming.append(packet)) return;
        if (jobs_.size() < 2)
            jobs_.push_back({{connection, inbox.incoming.id}, std::move(inbox.incoming.bytes)});
    } catch (const std::exception&) {
        // Invalid diagnostic traffic never closes a gameplay connection.
    }
    inbox.incoming = {};
    inbox.next = now + std::chrono::seconds(2);
}
std::optional<Receiver::Receipt> Receiver::poll() {
    using namespace std::chrono;
    try {
        if (saving_.valid()) {
            if (saving_.wait_for(seconds(0)) != std::future_status::ready) return {};
            auto result = saving_.get();
            if (!result.id.empty()) return result;
        }
        const auto now = steady_clock::now();
        if (jobs_.empty() && now < maintenance_) return {};
        Job job{};
        if (!jobs_.empty()) {
            job = std::move(jobs_.front());
            jobs_.pop_front();
        }
        maintenance_ = now + hours(12);
        saving_ = std::async(std::launch::async, [root = directory_, days = days_, job = std::move(job)] {
            store(root, days, job.receipt.id, job.bytes);
            return job.receipt;
        });
    } catch (const std::exception& error) {
        std::cerr << "Report storage unavailable: " << error.what() << '\n';
    }
    return {};
}
} // namespace multiplayer::diagnostics
