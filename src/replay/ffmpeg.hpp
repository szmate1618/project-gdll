#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace viewer::replay {
using Bytes = std::vector<unsigned char>;
using Arguments = std::vector<std::string>;

// No shell. One writer owns stdin and calls finish. The encoder has a
// concurrent stdout reader, which must drain the pipe before destruction.
class Ffmpeg {
public:
    explicit Ffmpeg(Arguments arguments, bool readOutput = false);
    ~Ffmpeg();
    Ffmpeg(const Ffmpeg&) = delete;
    Ffmpeg& operator=(const Ffmpeg&) = delete;
    void write(const Bytes& data);
    std::size_t read(unsigned char* data, std::size_t size);
    bool finish();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace viewer::replay
