#include "video.hpp"
#include "ffmpeg.hpp"
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace viewer::replay {
struct Encoder::Impl {
    struct Input { Bytes pixels; int missing; };
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<Input> incoming;
    std::deque<Packet> outgoing;
    bool closing = false;
    std::string error;
    std::thread worker;

    void fail(const char* message) {
        std::lock_guard<std::mutex> lock(mutex);
        if (error.empty()) error = message;
        ready.notify_all();
    }
    void run(Format format) {
        try {
            VideoEncoder encoder(format,VideoEncoder::Input::Capture,[&](Packet frame) {
                std::lock_guard<std::mutex> lock(mutex);
                outgoing.push_back(std::move(frame));
            });
            Bytes previous;
            for (;;) {
                std::unique_lock<std::mutex> lock(mutex);
                ready.wait(lock, [&]{ return closing || !incoming.empty(); });
                if (incoming.empty()) break;
                auto frame = std::move(incoming.front());
                incoming.pop_front();
                lock.unlock();
                ready.notify_all();
                for (int i=0; i<frame.missing; ++i) encoder.capture(previous);
                encoder.capture(frame.pixels);
                previous = std::move(frame.pixels);
            }
            encoder.finish();
        } catch (const std::exception& e) { fail(e.what()); }
    }
};

Encoder::Encoder(Format format) : impl_(std::make_unique<Impl>()) {
    impl_->worker = std::thread([this,format]{ impl_->run(format); });
}
Encoder::~Encoder() { close(); }
void Encoder::close() {
    if (!impl_->worker.joinable()) return;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->closing = true;
        impl_->ready.notify_one();
    }
    impl_->worker.join();
}
bool Encoder::submit(Bytes& pixels, int missing, bool wait) {
    std::unique_lock<std::mutex> lock(impl_->mutex);
    if (wait) impl_->ready.wait(lock,[&]{
        return impl_->incoming.size() < 4 || impl_->closing || !impl_->error.empty();
    });
    if (impl_->incoming.size() >= 4 || impl_->closing || !impl_->error.empty()) return false;
    impl_->incoming.push_back({std::move(pixels), missing});
    impl_->ready.notify_one();
    return true;
}
std::deque<Packet> Encoder::collect() {
    std::deque<Packet> packets;
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->error.empty()) throw std::runtime_error(impl_->error);
    packets.swap(impl_->outgoing);
    return packets;
}
} // namespace viewer::replay
