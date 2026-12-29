#include "outbox.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <vector>

namespace multiplayer::diagnostics {
namespace {
constexpr std::size_t maxPending = 8;
constexpr double receiptTimeout = 30;
bool expired(const fs::directory_entry& entry) {
    return fs::file_time_type::clock::now() - entry.last_write_time() > std::chrono::hours(24 * localDays);
}
} // namespace
Outbox::Outbox(fs::path directory) : root_(std::move(directory)), pending_(root_ / "pending") {
    try { scan(); } catch (const std::exception&) {}
}
void Outbox::scan() {
    if (!fs::exists(pending_)) return;
    if (!fs::is_directory(fs::symlink_status(pending_))) throw std::runtime_error("Invalid pending directory");
    std::vector<fs::directory_entry> files;
    for (const auto& entry : fs::directory_iterator(pending_)) {
        const auto ext = entry.path().extension();
        if (!fs::is_regular_file(entry.symlink_status()) || !validId(entry.path().stem().string()) ||
            (ext != ".manual" && ext != ".auto" && ext != ".part")) continue;
        if (expired(entry)) fs::remove(entry);
        else if (ext != ".part") files.push_back(entry);
    }
    if (address_.empty()) return;
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) { return a.last_write_time() < b.last_write_time(); });
    for (const auto& entry : files) {
        const bool automatic = entry.path().extension() == ".auto";
        std::ifstream in(entry.path(), std::ios::binary);
        char address[128]{};
        if (!in.getline(address, sizeof address) || address != address_) continue;
        in.close(); // Windows blocks deletion while this stream is open.
        if (automatic && !automatic_) fs::remove(entry);
        else if (waiting_.size() < maxPending)
            waiting_.push_back({entry.path(), entry.path().stem().string(), automatic});
    }
}
void Outbox::connect(const std::string& address) {
    address_ = address;
    waiting_.clear();
    sending_.clear();
    offset_ = 0;
    attempts_ = 0;
    next_ = 0;
    status_.clear();
    automatic_ = false;
    try {
        const auto consent = root_ / "automatic.enabled";
        automatic_ = fs::exists(consent) && readFile(consent, 128) == address;
        scan();
    } catch (const std::exception&) {
        status_ = "Could not read the local report queue.";
    }
}
void Outbox::setAutomatic(bool enabled) {
    if (address_.empty() || enabled == automatic_) return;
    const auto consent = root_ / "automatic.enabled";
    if (enabled) {
        privateDirectory(root_);
        const auto temporary = root_ / (newId() + ".part");
        writeFile(temporary, address_);
        // A failed change must not leave a partial address granting permission.
        if (fs::exists(consent)) fs::remove(consent);
        fs::rename(temporary, consent);
        automatic_ = true;
    } else {
        automatic_ = false;
        fs::remove(consent);
        connect(address_);
    }
}
void Outbox::enqueue(const Report& report) {
    if (address_.empty() || (report.automatic && !automatic_)) throw std::runtime_error("Reports are disabled");
    privateDirectory(pending_);
    std::size_t count = 0;
    for (const auto& file : fs::directory_iterator(pending_))
        if (file.path().extension() == ".auto" || file.path().extension() == ".manual") ++count;
    if (count >= maxPending) throw std::runtime_error("Report queue is full");
    const auto bytes = report.encode();
    const auto path = pending_ / (report.id + (report.automatic ? ".auto" : ".manual"));
    const auto temp = pending_ / (report.id + ".part");
    try {
        writeFile(temp, address_ + "\n" + bytes);
        fs::rename(temp, path);
    } catch (...) {
        std::error_code ec;
        fs::remove(temp, ec);
        throw;
    }
    waiting_.push_back({path, report.id, report.automatic});
    status_ = "Queued for delivery to this server.";
}
void Outbox::pump(double seconds, const Send& send) {
    if (waiting_.empty() || seconds < next_ || attempts_ >= 3) return;
    const auto& head = waiting_.front();
    try {
        if (sending_.empty()) {
            auto bytes = readFile(head.path, maxReport + 128);
            const auto prefix = address_ + "\n";
            if (bytes.compare(0, prefix.size(), prefix) != 0) throw std::runtime_error("Wrong destination");
            bytes.erase(0, prefix.size());
            const auto report = Report::decode(bytes);
            if (report.id != head.id || report.automatic != head.automatic || (head.automatic && !automatic_))
                throw std::runtime_error("Unexpected report");
            sending_ = std::move(bytes);
        }
        // A missing final receipt may also mean a full disk or a busy server.
        if (offset_ == sending_.size()) offset_ = 0;
        if (!send(chunk(head.id, sending_, offset_))) { next_ = seconds + .1; return; }
        offset_ = std::min(sending_.size(), offset_ + chunkSize);
        if (offset_ == sending_.size()) {
            ++attempts_;
            next_ = seconds + receiptTimeout;
            if (attempts_ == 3) status_ = "Awaiting confirmation. Will retry on reconnect.";
        } else next_ = seconds + .0625; // At most 128 KiB/s.
    } catch (const std::exception&) {
        status_ = "Could not read a queued report.";
        waiting_.pop_front();
        sending_.clear();
        offset_ = 0;
        attempts_ = 0;
    }
}
void Outbox::acknowledge(std::string_view id) {
    if (waiting_.empty() || sending_.empty() || offset_ != sending_.size() || id != waiting_.front().id) return;
    std::error_code ec;
    fs::remove(waiting_.front().path, ec);
    status_ = ec ? "Delivered. Local queue cleanup failed." : "Delivered report " + std::string(id.substr(0, 8)) + ".";
    waiting_.pop_front();
    sending_.clear();
    offset_ = 0;
    attempts_ = 0;
    // Space consecutive reports beyond the receiver's two-second rate limit.
    next_ = next_ - receiptTimeout + 2.5;
}
} // namespace multiplayer::diagnostics
