#include "report.hpp"
#include <json.hpp>
#include <openssl/rand.h>
#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace multiplayer::diagnostics {
namespace {
void require(bool ok) {
    if (!ok) throw std::runtime_error("Invalid diagnostic report");
}
void integer(std::string& out, std::size_t n) {
    for (unsigned i = 0; i < 4; ++i) out.push_back(char((n >> (8*i)) & 255));
}
std::string_view take(std::string_view& in, std::size_t n) {
    require(in.size() >= n);
    const auto value = in.substr(0, n);
    in.remove_prefix(n);
    return value;
}
std::uint32_t number(std::string_view& in) {
    const auto field = take(in, 4);
    std::uint32_t n = 0;
    for (unsigned i = 0; i < 4; ++i) n |= std::uint32_t(std::uint8_t(field[i])) << (8*i);
    return n;
}
void validate(const Report& r) {
    require(validId(r.id) && !r.build.empty() && r.build.size() <= 96 && r.created && r.protocol);
    require(r.build.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == std::string::npos);
    require(r.comment.size() <= 2048);
    bool any = !r.comment.empty();
    for (int i = 0; i < Count; ++i) {
        const auto& file = r.files[i];
        if (file.empty()) continue;
        any = true;
        require(file.size() <= (i == Log ? maxLog : i == Dump ? maxDump : 16384));
        if (i == Dump) require(file.size() >= 32 && file.compare(0, 4, "MDMP") == 0);
        if (r.automatic) require(i == Log && file.size() <= 7168);
    }
    require(any && (!r.automatic || r.comment.empty()));
}
} // namespace
std::string utc(std::time_t time) {
    std::tm broken{};
#ifdef _WIN32
    if (gmtime_s(&broken, &time)) return {};
#else
    if (!gmtime_r(&time, &broken)) return {};
#endif
    char out[32]{};
    std::strftime(out, sizeof out, "%Y-%m-%dT%H:%M:%SZ", &broken);
    return out;
}
std::string newId() {
    unsigned char random[16];
    if (RAND_bytes(random, sizeof random) != 1) throw std::runtime_error("Cannot generate report ID");
    std::string id;
    for (auto byte : random) {
        constexpr char hex[] = "0123456789abcdef";
        id += hex[byte >> 4];
        id += hex[byte & 15];
    }
    return id;
}
bool validId(std::string_view id) {
    return id.size() == idLength && id.find_first_not_of("0123456789abcdef") == std::string::npos;
}
void privateDirectory(const fs::path& path) {
    fs::create_directories(path);
    if (!fs::is_directory(fs::symlink_status(path))) throw std::runtime_error("Invalid diagnostic directory");
#ifndef _WIN32
    fs::permissions(path, fs::perms::owner_all);
#endif
}
void writeFile(const fs::path& path, std::string_view bytes) {
    std::ofstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.open(path, std::ios::binary);
    out.write(bytes.data(), std::streamsize(bytes.size()));
    out.close();
}
std::string readFile(const fs::path& path, std::size_t limit) {
    require(fs::is_regular_file(fs::symlink_status(path)));
    const auto size = fs::file_size(path);
    require(size <= limit);
    std::string result(std::size_t(size), '\0');
    std::ifstream in(path, std::ios::binary);
    if (!in.read(result.data(), std::streamsize(size))) throw std::runtime_error("Cannot read diagnostic file");
    return result;
}
std::string Report::manifest() const {
    validate(*this);
    nlohmann::json result{{"schema", 1}, {"report_id", id}, {"client_build", build}, {"protocol", protocol},
                          {"created_utc", utc(created)}, {"type", automatic ? "network_failure" : "manual"}};
    if (!comment.empty()) result["comment"] = comment;
    result["files"] = nlohmann::json::object();
    for (int i = 0; i < Count; ++i)
        if (!files[i].empty()) result["files"][names[i]] = files[i].size();
    return result.dump(2) + "\n";
}
std::string Report::encode() const {
    validate(*this);
    std::string bytes = "GDR1" + id;
    integer(bytes, protocol);
    integer(bytes, created);
    integer(bytes, automatic);
    auto field = [&](const std::string& value) {
        integer(bytes, value.size());
        bytes += value;
    };
    field(build);
    field(comment);
    for (const auto& file : files) field(file);
    return bytes;
}
Report Report::decode(std::string_view bytes) {
    require(bytes.size() <= maxReport && take(bytes, 4) == "GDR1");
    Report r;
    r.id = take(bytes, idLength);
    r.protocol = number(bytes);
    r.created = number(bytes);
    const auto type = number(bytes);
    require(type <= 1);
    r.automatic = type == 1;
    auto field = [&] { return take(bytes, number(bytes)); };
    r.build = field();
    r.comment = field();
    for (auto& file : r.files) file = field();
    require(bytes.empty());
    validate(r);
    return r;
}
std::string chunk(const std::string& id, std::string_view bytes, std::size_t offset) {
    require(validId(id) && offset < bytes.size() && bytes.size() <= maxReport);
    auto result = id;
    integer(result, bytes.size());
    integer(result, offset);
    result += bytes.substr(offset, chunkSize);
    return result;
}
bool Assembly::append(std::string_view packet) {
    const auto next = take(packet, idLength);
    const auto size = number(packet), offset = number(packet);
    require(validId(next) && size <= maxReport && offset < size &&
            packet.size() == std::min<std::size_t>(chunkSize, size - offset));
    if (!offset) {
        id = next;
        bytes.clear();
        total = size;
    }
    require(next == id && size == total && offset == bytes.size());
    bytes += packet;
    return bytes.size() == total;
}
} // namespace multiplayer::diagnostics
