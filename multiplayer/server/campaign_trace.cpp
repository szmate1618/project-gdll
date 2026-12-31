#include "campaign_trace.hpp"
#if GD_CAMPAIGN_TRACE
#include "world.hpp"
#include "player_eyesight.hpp"

#include <zstd.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <sstream>
#include <thread>

namespace multiplayer {
namespace {
using namespace std::chrono_literals;
using Players = std::map<std::uint32_t, ServerPlayer>;
using Event = viewer::ZombieTrace::Event;

struct Stamp {
    std::uint64_t tick = 0;
    double seconds = 0, hour = 0;
    std::uint32_t mission = 0, attempt = 0;
};

// The writer only sees value copies and static labels. Positions use world
// metres, X east, Y up, Z south.
struct Row {
    Stamp time;
    std::optional<Event> event; // Empty for the periodic player track.
    std::size_t zombie = 0;
    viewer::ZombieState state{};
    viewer::ZombieSight sight{};
    viewer::ZombieSight observed{};
    double awareness = 0;
    bool suspended = false;
    glm::vec3 feet{}, forward{}, target{};
    double targetAge = 0;
    viewer::ZombieTrace::Probe probe{};
    std::optional<viewer::NoiseEvent> noise;
    std::uint32_t player = 0;
    glm::vec3 playerFeet{};
    float speed = 0, eyeHeight = 0;
    bool indoors = false, interested = false;
    std::optional<ReplicationView> view;
};

// Estimate just the projection of the torso. Scene occlusion, contrast,
// packet delivery and the displayed animation frame are unknown to the host.
bool inView(const ReplicationView& view, glm::vec3 feet) {
    const auto offset = feet + glm::vec3(0, 1.2f, 0) - view.eye;
    const auto yaw = glm::radians(view.yaw), pitch = glm::radians(view.pitch);
    const glm::vec3 forward(std::cos(yaw)*std::cos(pitch), std::sin(pitch), std::sin(yaw)*std::cos(pitch));
    const glm::vec3 right(-std::sin(yaw), 0, std::cos(yaw));
    const float height = glm::dot(offset, forward) * std::tan(glm::radians(view.verticalFov)*.5f);
    return height > 0 && std::abs(glm::dot(offset, right)) <= height * view.aspect &&
           std::abs(glm::dot(offset, glm::cross(right, forward))) <= height;
}

void writeRow(std::ostream& out, const Row& row) {
    static constexpr const char* events[] = {"sight","chase","state","position","heard","follow","radio","removed","damage"};
    static constexpr const char* states[] = {"idle","looking","investigating","chasing","attacking","hiding",
                                             "midnight","houseInvestigating","searching"};
    static constexpr const char* sights[] = {"none","partial","full"};
    static constexpr const char* barriers[] = {"clear","invalid","interior","geometry","trunk","window","door","prop","shrub","crop"};
    static constexpr const char* noises[] = {"generic","footstep","landing","rustle","dryRustle","twigSnap",
                                             "doorSlam","doorBreak","zombieImpact","splash"};
    const auto point = [&](glm::vec3 p) { out << p.x << ',' << p.y << ',' << p.z; };
    const auto emptyFields = [&](int count) { for (int i = 1; i < count; ++i) out << ','; };
    const auto& t = row.time;
    out << t.tick << ',' << t.seconds << ',' << t.hour << ',' << t.mission << ',' << t.attempt << ','
        << (row.event ? events[std::size_t(*row.event)] : "player") << ',';
    if (row.event) {
        out << row.zombie << ',' << states[std::size_t(row.state)] << ',' << sights[std::size_t(row.sight)]
            << ',' << row.suspended << ',';
        point(row.feet);
        out << ',' << row.forward.x << ',' << row.forward.z << ',';
        if (row.targetAge >= 0) {
            point(row.target);
            out << ',' << row.targetAge;
        } else emptyFields(4);
    } else emptyFields(13);
    out << ',';
    if (row.player) {
        out << row.player << ',';
        point(row.playerFeet);
        out << ',' << row.eyeHeight << ',' << row.indoors << ',' << row.speed << ',';
        if (row.event) out << glm::distance(row.playerFeet, row.feet);
        out << ',';
        if (row.event && row.view) out << inView(*row.view, row.feet);
        out << ',';
        if (row.view) out << row.view->maxDistance;
        out << ',';
        if (row.event) out << row.interested;
    } else emptyFields(11);
    out << ',';
    if (row.event == Event::sight || row.event == Event::chase) out << row.probe.reason;
    out << ',';
    if (row.event) out << row.awareness;
    out << ',';
    if (row.event == Event::sight || row.event == Event::chase) out << sights[std::size_t(row.observed)];
    for (std::size_t i = 0; i < row.probe.rays.size(); ++i) {
        out << ',';
        if (i < row.probe.count) out << barriers[std::size_t(row.probe.rays[i])];
    }
    out << ',';
    if (row.noise) {
        const auto& noise = *row.noise;
        out << noises[std::size_t(noise.kind)] << ',';
        point(noise.position);
        out << ',' << noise.decibels << ',' << viewer::noiseLevelAt(noise, row.feet);
    } else emptyFields(6);
    out << '\n';
}

class Recorder final : public CampaignTrace {
public:
    Recorder(const Scene& scene, const Players& players, const std::filesystem::path& file)
        : scene_(scene), players_(players), nextIdle_(scene.zombies.instances.size()), output_(file, std::ios::binary) {
        if (!output_) throw std::runtime_error("cannot open events.csv.zst");
        batch_.imbue(std::locale::classic());
        batch_ << std::fixed << std::setprecision(3)
                << "# gd-campaign-trace-v2\n"
                << "tick,seconds,hour,mission,attempt,event,zombie,state,sight,suspended,x,y,z,forward_x,forward_z,"
                   "target_x,target_y,target_z,target_age_s,player,px,py,pz,eye_height,indoors,speed_m_s,distance_m,"
                   "in_view,view_limit_m,interested,reason,awareness,observed,head,chest,pelvis,"
                   "left_shoulder,right_shoulder,left_knee,right_knee,noise,nx,ny,nz,source_db,heard_db\n";
        std::cerr << "Campaign trace: " << file << '\n';
        worker_ = std::thread([this] { drain(); });
    }
    ~Recorder() override {
        stopping_.store(true);
        worker_.join();
        batch_ << "# end dropped=" << dropped_ << " capped=" << capped_ << '\n';
        flushBatch();
        output_.close();
        if (!output_ || dropped_ || capped_)
            std::cerr << "Incomplete campaign trace: dropped=" << dropped_ << " capped=" << capped_
                      << " write_error=" << !output_ << '\n';
    }

    void step(std::uint64_t tick, double seconds, std::uint32_t mission, std::uint32_t attempt) override {
        if (attempt != time_.attempt) std::fill(nextIdle_.begin(), nextIdle_.end(), 0);
        samplePositions = attempt != time_.attempt || tick % 30 == 0;
        time_ = {tick, seconds, scene_.dayNight.hourAt(seconds), mission, attempt};
        if (!samplePositions) return;
        for (const auto& [id, player] : players_) if (player.playing()) {
            Row row;
            fillPlayer(row, id);
            push(row);
        }
    }

    void record(const viewer::ZombieBehavior& b, Event event, const viewer::ZombiePlayer* player,
                const Probe* probe, const viewer::NoiseEvent* noise) override {
        if (b.zombie >= scene_.zombies.instances.size() || capped_.load(std::memory_order_relaxed)) return;
        const auto& actor = scene_.zombies.instances[b.zombie];
        // Deployment retires thousands of distant idle entries before their
        // first probe. Keep the queue available for actual encounters.
        if (event == Event::removed && b.state == viewer::ZombieState::idle && !b.perception.initialized) return;
        if (b.zombie < nextIdle_.size()) {
            auto& next = nextIdle_[b.zombie];
            if (event == Event::sight && b.state == viewer::ZombieState::idle &&
                b.awareness.previous == viewer::ZombieSight::none && b.awareness.level == 0 && !actor.walking) {
                if (time_.tick < next) return;
                next = time_.tick + 300;
            } else next = 0;
        }
        const auto& root = actor.restRoot;
        Row row;
        row.event = event;
        row.zombie = b.zombie;
        row.feet = root[3];
        row.forward = root[2];
        row.state = b.state;
        row.sight = b.sight;
        row.observed = b.awareness.previous;
        row.awareness = b.awareness.level;
        row.suspended = b.perceptionSuspended;
        row.target = b.target;
        row.targetAge = b.targetObservedSeconds > 0 ? time_.seconds - b.targetObservedSeconds : -1;
        if (probe) row.probe = *probe;
        if (noise) row.noise = *noise;
        else if (event != Event::radio) fillPlayer(row, player ? player->id : b.targetPlayer);
        push(row);
    }

private:
    void fillPlayer(Row& row, std::uint32_t id) const {
        const auto found = players_.find(id);
        if (found == players_.end() || !found->second.playing()) return;
        const auto& p = found->second;
        row.player = id;
        row.playerFeet = p.controller.feet();
        row.eyeHeight = p.controller.eyeHeight();
        row.speed = glm::length(p.velocity);
        row.indoors = p.house.house().has_value();
        row.interested = p.replication.selectedPreviously(row.zombie);
        if (p.replicationView && glm::distance(p.replicationView->eye, p.camera.position()) <= 30.f) {
            row.view = *p.replicationView;
            const auto scale = 1.f / std::tan(glm::radians(row.view->verticalFov)*.5f);
            row.view->maxDistance = viewer::eyesightRenderSettings(p.vitals.attributes(), scale).invisibleDistance;
        }
    }

    // One simulation producer, one file consumer. Publish completed slots
    // and only reuse them after the consumer has finished the whole batch.
    void push(Row& row) {
        if (capped_.load(std::memory_order_relaxed)) return;
        const auto end = published_.load(std::memory_order_relaxed);
        if (end - consumed_.load(std::memory_order_acquire) == queue_.size()) {
            ++dropped_;
            return;
        }
        row.time = time_;
        queue_[end % queue_.size()] = row;
        published_.store(end + 1, std::memory_order_release);
    }

    // Independent Zstandard frames keep earlier rows readable after an
    // interrupted session. Only the worker and the final close touch I/O.
    void flushBatch() noexcept {
        try {
            const auto text = batch_.str();
            if (text.empty()) return;
            compressed_.resize(ZSTD_compressBound(text.size()));
            const auto size = ZSTD_compress(compressed_.data(), compressed_.size(), text.data(), text.size(), 1);
            if (ZSTD_isError(size)) output_.setstate(std::ios::badbit);
            else output_.write(compressed_.data(), std::streamsize(size)).flush();
            batch_.str({});
        } catch (...) {
            output_.setstate(std::ios::badbit);
        }
    }

    void drain() {
        constexpr std::streamoff limit = 128 * 1024 * 1024;
        auto nextFlush = std::chrono::steady_clock::now() + 500ms;
        std::size_t start = 0;
        for (;;) {
            const bool last = stopping_.load();
            const auto end = published_.load(std::memory_order_acquire);
            while (start != end) {
                writeRow(batch_, queue_[start++ % queue_.size()]);
                if (start % 128 == 0) {
                    consumed_.store(start, std::memory_order_release);
                    if (batch_.tellp() >= 96 * 1024) flushBatch();
                    if (!output_ || output_.tellp() >= limit) {
                        capped_ = true;
                        return;
                    }
                }
            }
            consumed_.store(start, std::memory_order_release);
            if (last) return;
            if (std::chrono::steady_clock::now() >= nextFlush) {
                flushBatch();
                nextFlush = std::chrono::steady_clock::now() + 500ms;
            }
            std::this_thread::sleep_for(50ms);
        }
    }

    const Scene& scene_;
    const Players& players_;
    std::vector<std::uint64_t> nextIdle_; // One stationary idle miss per five seconds at 60 Hz.
    Stamp time_;
    std::ofstream output_;
    std::ostringstream batch_;
    std::vector<char> compressed_;
    std::array<Row, 8192> queue_;
    std::atomic<std::size_t> published_{0}, consumed_{0};
    std::size_t dropped_ = 0;
    std::atomic<bool> stopping_{false}, capped_{false};
    std::thread worker_;
};
} // namespace

std::unique_ptr<CampaignTrace> CampaignTrace::open(const Scene& scene, const Players& players) noexcept {
    const char* directory = std::getenv("GD_CAMPAIGN_TRACE_DIR");
    if (!directory || !*directory || !scene.campaignMode) return {};
    try {
        const auto base = std::filesystem::u8path(directory);
        std::filesystem::create_directories(base);
        const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        // Claim a fresh directory, even for simultaneous host processes.
        for (unsigned i = 0; i < 100; ++i) {
            const auto path = base / ("campaign-" + std::to_string(stamp) + "-" + std::to_string(i));
            if (std::filesystem::create_directory(path))
                return std::make_unique<Recorder>(scene, players, path / "events.csv.zst");
        }
        throw std::runtime_error("no free campaign trace directory");
    } catch (const std::exception& e) {
        std::cerr << "Campaign trace disabled: " << e.what() << '\n';
        return {};
    }
}
} // namespace multiplayer
#endif
