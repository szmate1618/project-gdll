#include "client/menu_movie.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using Movie = multiplayer::MenuMovie;
using Update = Movie::Update;
using namespace std::chrono_literals;

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

Update frameAt(Movie& movie, double seconds) {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    for (;;) {
        const auto update = movie.advance(seconds);
        if (update != Update::Waiting) return update;
        require(std::chrono::steady_clock::now() < deadline, "Decoder stalled");
        std::this_thread::sleep_for(100us);
    }
}

double sky(const std::vector<std::uint8_t>& frame) {
    double sum = 0;
    for (int y = 40; y < 200; y += 4)
        for (int x = 500; x < 900; x += 4)
            sum += frame[(y * 1280 + x) * 4 + 2];
    return sum / 4000;
}
}

int main(int argc, char** argv) try {
    require(argc == 2, "Expected UI directory");
    const std::filesystem::path ui = argv[1];
    for (const auto& file : {"missing.m1v", "above-town.jpg"}) {
        Movie broken(ui / file);
        require(frameAt(broken, 0) == Update::Failed && broken.pixels().empty(), "Bad input must leave the still visible");
    }
    Movie movie(ui / "above-town.m1v");
    require(frameAt(movie, 5) == Update::Frame, "Missing first frame");
    const auto first = movie.pixels();
    require(first.size() == 1280 * 720 * 4 && first[3] == 255, "Expected opaque 720p title frames");
    const auto night = sky(first);
    // Drive the real decoder with an accelerated UI clock, across the seam
    // and through the second strike. A repeated UI draw gets no second cue.
    for (int i = 1; i <= 630; ++i) {
        const double now = 5 + i / 30.;
        const auto update = frameAt(movie, now);
        const auto& pixels = movie.pixels();
        const bool strike = i == 114 || i == 624;
        require(update == (strike ? Update::Lightning : Update::Frame), "Unexpected lightning cue");
        require(movie.advance(now + .01) == Update::Waiting, "Repeated a texture upload or thunder cue");
        if (strike) require(sky(pixels) > night + 55, "Lightning cue must coincide with the bright sky");
        if (i == 300) require(pixels != first && std::abs(sky(pixels) - night) < 20, "Movement must continue after dark");
        if (i == 509) {
            double change = 0;
            for (std::size_t j = 0; j < first.size(); j += 4) change += std::abs(first[j] - pixels[j]);
            require(change > 0 && change / (1280 * 720) < 4, "Visible cut or duplicate frame at loop boundary");
        }
        if (i == 510) require(pixels == first, "17 seconds must return exactly to the first frame");
    }
    std::cout << "Above Town 720p loop, strike timing and fallback passed.\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
