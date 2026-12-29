#pragma once
#include "report.hpp"
#include <deque>
#include <functional>

namespace multiplayer::diagnostics {
// Endpoint binding is local metadata. Only encoded Report bytes go on the wire.
class Outbox {
public:
    explicit Outbox(fs::path directory);
    void connect(const std::string& address);
    bool automatic() const { return automatic_; }
    void setAutomatic(bool enabled);
    void enqueue(const Report& report);
    using Send = std::function<bool(std::string_view)>;
    void pump(double seconds, const Send& send);
    void acknowledge(std::string_view id);
    const std::string& status() const { return status_; }
private:
    struct Pending { fs::path path; std::string id; bool automatic; };
    fs::path root_, pending_;
    std::string address_, status_;
    bool automatic_ = false;
    std::deque<Pending> waiting_;
    std::string sending_;
    std::size_t offset_ = 0;
    unsigned attempts_ = 0;
    double next_ = 0;
    void scan();
};
} // namespace multiplayer::diagnostics
