#include "diagnostics/client.hpp"
#include "diagnostics/receiver.hpp"
#include "frame_timing.hpp"
#include "network.hpp"
#include "settings.hpp"
#include <chrono>
#include <csignal>
#include <iostream>
#include <thread>
#include <stdexcept>

namespace {
using namespace multiplayer;
using namespace multiplayer::diagnostics;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
template <typename F> void rejects(F operation) {
    try { operation(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error("Invalid report accepted");
}
void performance(Client& client) {
    viewer::FrameInterval period;
    period.add({17,10,1,1,4,0,3});
    period.add({18,70,3,2,42,1,21});
    client.performance(period,{2,15,12},4.75);
    client.performance(period,{},std::nullopt);
}
void privacy(const fs::path& root) {
    require(rejectedMessage(4, "peer token /home/secret").find("secret") == std::string::npos &&
        rejectedMessage(2, "Invalid authoritative inventory").find("inventory") != std::string::npos,
        "Unsafe or unhelpful network error label");
    Client client(root, root / "missing", true);
    require(!client.capturing(), "Missing helper must be optional");
    client.record("before welcome");
    client.welcome("127.0.0.1:8000");
    std::string sent;
    auto send = [&](std::string_view packet) { sent = packet; return true; };
    client.failure("snapshot timeout", 1, send);
    performance(client);
    require(sent.empty() && !fs::exists(root / "pending"), "Default automatic reporting must be off");
    auto manual = client.snapshot({}, {});
    const auto& text = manual.files[Log];
    require(text.find("perf frames=2 fps=25.00 cpu_sim_ms=2.00 cpu_render_ms=23.00")!=std::string::npos &&
            text.find("gpu_samples=2 gpu_ms=7.50 gpu_max_ms=12.00 server_ms_per_tick=4.75")!=std::string::npos &&
            text.find("worst_frame=18 worst_ms=70.00")!=std::string::npos &&
            text.find("gpu_samples=0 gpu_ms=na")!=std::string::npos, "Missing or inaccurate frame diagnostics");
    Selection hidden;
    hidden.include[Log]=false;
    require(client.snapshot(hidden,{}).files[Log].empty(), "Deselected log still included timing data");
    require(!manual.automatic && !manual.files[Log].empty() && !manual.files[Settings].empty() &&
        manual.files[System].empty() && manual.files[Hardware].empty() && manual.files[Dump].empty(), "Unsafe defaults");
    const auto frozen = manual.manifest();
    client.record("after preview");
    require(manual.files[Log].find("after preview") == std::string::npos && manual.manifest() == frozen,
        "Preview changed while playing");
    require(manual.files[Log].find("127.0.0.1") == std::string::npos, "Address in diagnostic log");
    for (const auto& bad : {std::string(""), std::string(32,'/'), std::string(35,'b')}) {
        auto wrong = manual;
        wrong.id = bad;
        rejects([&] { wrong.encode(); });
    }
    const auto encoded = manual.encode();
    rejects([&] { Report::decode(encoded + "extra"); });
    rejects([&] { Report::decode(encoded.substr(0, encoded.size() - 1)); });
    auto invalid = manual;
    invalid.automatic = true;
    rejects([&] { invalid.encode(); });
    invalid = manual;
    invalid.files[Dump] = "invalid";
    rejects([&] { invalid.encode(); });
    rejects([&] { Assembly{}.append(chunk(manual.id, encoded, 1)); });
    client.outbox.setAutomatic(true);
    client.welcome("127.0.0.1:8000");
    performance(client);
    client.failure("command acknowledgement timeout", 7, send);
    Assembly assembly;
    require(assembly.append(sent), "Automatic failure must fit a single chunk");
    const auto report = Report::decode(assembly.bytes);
    require(report.automatic && report.files[Log].find("command acknowledgement timeout") != std::string::npos &&
        report.files[Log].find("perf frames=") == std::string::npos &&
        report.files[Log].find("before welcome") == std::string::npos, "Wrong automatic scope");
    for (int i = 1; i < Count; ++i) require(report.files[i].empty(), "Automatic attachment leak");
    sent.clear();
    client.outbox.connect("127.0.0.1:8001");
    client.outbox.pump(10, send);
    require(!client.outbox.automatic() && sent.empty(), "Queued report went to another endpoint");
    require(fs::is_regular_file(root / "pending" / (report.id + ".auto")),
        "Connecting to another endpoint discarded the queued report");
    client.outbox.connect("127.0.0.1:8000");
    client.outbox.setAutomatic(false);
    client.outbox.pump(11, send);
    require(sent.empty(), "Revoked automatic report was sent");
    require(fs::is_empty(root / "pending"), "Revoked automatic report remained on disk");
    client.outbox.enqueue(manual);
    fs::last_write_time(root / "pending" / (manual.id + ".manual"),
        fs::file_time_type::clock::now() - std::chrono::hours(24 * 15));
    Outbox expired(root);
    require(fs::is_empty(root / "pending"), "Old pending file retained");
    const auto readonly = root / "not-a-directory";
    writeFile(readonly, "keep");
    Client fallback(readonly, {}, false);
    fallback.record("memory fallback");
    require(fallback.snapshot({}, {}).files[Log].find("memory fallback") != std::string::npos &&
        readFile(readonly, 64) == "keep", "Unavailable storage must preserve the game and existing file");
    fallback.welcome("127.0.0.1:8000");
    rejects([&] { fallback.outbox.enqueue(manual); });
}
void loopback(const fs::path& root) {
    using Clock = std::chrono::steady_clock;
    const auto store = root / "server";
    const auto old = store / "2000-01-01" / newId();
    fs::create_directories(old);
    writeFile(old / "manifest.json", "{}");
    writeFile(old / "crash.dmp", "expired");
    const auto unrelated = store / "2000-01-01" / "other";
    writeFile(unrelated, "keep");
    Network server, client;
    server.listen(0, true);
    const auto address = "127.0.0.1:" + std::to_string(server.listeningPort());
    const auto connection = client.connect(address);
    Report r;
    r.id = newId();
    r.build = "beta-123";
    r.protocol = protocolVersion;
    r.created = std::uint32_t(std::time(nullptr));
    r.comment = "<test> quoted \" text";
    r.files[Log] = std::string(24000, 'x');
    r.files[Dump] = "MDMP" + std::string(20000, '\0');
    {
        Outbox before(root / "client");
        before.connect(address);
        before.enqueue(r);
        before.pump(0, [](auto) { return true; });
        before.acknowledge(r.id);
        require(!fs::is_empty(root / "client/pending"), "Early ACK removed pending data");
    }
    Outbox sender(root / "client");
    sender.connect(address);
    Receiver receiver(store, 30);
    Inbox inbox;
    bool welcomed = false, delivered = false;
    const auto start = Clock::now();
    while (!delivered && Clock::now() - start < std::chrono::seconds(8)) {
        const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
        require(server.receive().empty(), "Diagnostic traffic entered the game decoder");
        for (const auto& event : server.events)
            if (event.state == k_ESteamNetworkingConnectionState_Connected)
                server.send(event.connection, Welcome{1, {}, true}, true);
        for (const auto& [c, packet] : server.reportPackets) receiver.receive(inbox, c, packet);
        if (const auto ack = receiver.poll()) {
            require(ack->id == r.id, "Unexpected receipt");
            require(server.sendReport(ack->connection, ack->id), "Cannot send receipt");
        }
        for (const auto& message : client.receive())
            welcomed = std::get<Welcome>(message.second).acceptsReports;
        for (const auto& [c, id] : client.reportPackets) {
            require(c == connection && id == r.id, "Wrong ACK");
            sender.acknowledge(id);
            delivered = true;
        }
        if (welcomed) sender.pump(seconds, [&](auto packet) { return client.sendReport(connection, packet); });
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    const auto directory = store / utc(std::time(nullptr)).substr(0, 10) / r.id;
    require(delivered && fs::is_empty(root / "client/pending"), "Missing final receipt");
    require(readFile(directory / "manifest.json", 4096) == r.manifest(), "Manifest does not match preview");
    require(readFile(directory / names[Log], maxLog) == r.files[Log] &&
        readFile(directory / names[Dump], maxDump) == r.files[Dump], "Attachment mismatch");
    require(!fs::exists(directory / names[Settings]) && !fs::exists(directory / names[Hardware]) &&
        !fs::exists(directory / names[System]), "Unselected files appeared");
    require(!fs::exists(old) && fs::exists(unrelated), "Incorrect server retention");
    // Simulate a lost receipt. The original report remains immutable even if a
    // later attempt using the same ID brings different contents.
    r.files[Log] = "changed";
    const auto duplicate = r.encode();
    Inbox reconnect;
    for (std::size_t offset = 0; offset < duplicate.size(); offset += chunkSize)
        receiver.receive(reconnect, 9, chunk(r.id, duplicate, offset));
    std::optional<Receiver::Receipt> receipt;
    const auto deadline = Clock::now() + std::chrono::seconds(3);
    while (!receipt && Clock::now() < deadline) {
        receipt = receiver.poll();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    require(receipt && receipt->connection == 9 && receipt->id == r.id &&
        readFile(directory / names[Log], maxLog) == std::string(24000, 'x'), "Retry overwrote the original");
}
} // namespace
int main(int argc, char** argv) try {
    if (argc == 3 && std::string(argv[1]) == "--startup") {
        const auto root = fs::temp_directory_path() / ("godollo-capture-" + newId());
        {
            Client client(root, argv[2], true);
            require(client.capturing(), "Bundled crash handler failed to start");
        }
        // Windows may keep the helper's database handles open until process exit.
        std::error_code ec;
        fs::remove_all(root, ec);
        return 0;
    }
    if (argc == 4 && std::string(argv[1]) == "--crash-child") {
        Client client(argv[2], argv[3], true);
        if (!client.capturing()) return 77;
        client.record("synthetic crash");
        performance(client);
        std::raise(SIGSEGV);
        return 2;
    }
    if (argc == 3 && std::string(argv[1]) == "--inspect") {
        Client client(argv[2], {}, false);
        require(!client.capturing() && client.previous() && !client.previous()->dump.empty(), "Missing matching crash dump");
        Selection selection;
        selection.previous = true;
        const auto plain = client.snapshot(selection, {});
        require(plain.files[Log].find("synthetic crash") != std::string::npos &&
            plain.files[Log].find("worst_frame=18 worst_ms=70.00") != std::string::npos && plain.files[Dump].empty(),
            "Restart attached the wrong log or silently attached a dump");
        selection.include[Dump] = true;
        const auto report = client.snapshot(selection, {});
        require(Report::decode(report.encode()).files[Dump].size() > 1024, "Invalid native dump");
        std::cout << "Matched Crashpad dump: " << report.files[Dump].size() << " bytes\n";
        return 0;
    }
    const auto root = fs::temp_directory_path() / ("godollo-test-" + newId());
    fs::create_directory(root);
    privacy(root / "privacy");
    for (int i = 0; i < 7; ++i) {
        Client client(root / "rotation", {}, false);
        require(!client.previous() && !client.capturing(), "Clean exit misidentified as crash");
    }
    require(std::distance(fs::directory_iterator(root / "rotation/logs"), {}) == 5, "Incorrect log rotation");
    loopback(root / "loopback");
    fs::remove_all(root);
    std::cout << "Privacy, framing, restart, delivery, storage and retention passed.\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
