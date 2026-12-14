#include "tree_depth_order.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numeric>
#include <random>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
std::vector<viewer::VisibilityBounds> boxes(const std::vector<glm::vec3>& centers) {
    std::vector<viewer::VisibilityBounds> result;
    for (const auto center : centers) result.push_back({center-glm::vec3(1), center+glm::vec3(1)});
    return result;
}
void stableBands() {
    const auto bounds = boxes({{0,0,-40},{0,0,-9},{0,0,-15},{0,0,-8},
                               {0,0,-7.99f},{0,0,2},{0,0,-1016},{0,0,-5000}});
    std::vector<std::size_t> selected{7,0,2,6,1,5,4,3};
    viewer::TreeDepthOrder order(bounds);
    order.sort(selected, {0,0,0}, {0,0,-1});
    require(selected == std::vector<std::size_t>({5,4,2,1,3,0,7,6}),
            "Depth bands changed membership, tie order, boundaries or far-band clamping");
    const auto expected = selected;
    order.sort(selected, {0,0,0}, {0,0,-1});
    require(selected == expected, "Repeated depth ordering was unstable");
    selected = {7,6};
    order.sort(selected, {0,0,0}, {0,0,-1});
    require(selected == std::vector<std::size_t>({7,6}), "Same-band trees changed query order");
    selected = {2};
    order.sort(selected, {0,0,0}, {0,0,-1});
    require(selected == std::vector<std::size_t>({2}), "Scratch reuse retained a stale tree");
    selected.clear();
    order.sort(selected, {0,0,0}, {0,0,-1});
    require(selected.empty(), "Empty selection produced trees");
}
void cameraFramesAndSubset() {
    auto bounds = boxes({{10,0,0},{100,0,0},{30,0,0}});
    std::vector<std::size_t> selected{0,1,2};
    viewer::TreeDepthOrder(bounds).sort(selected, {50,0,0}, {-1,0,0});
    require(selected == std::vector<std::size_t>({1,2,0}), "Depth ordering ignored the translated camera direction");
    bounds = boxes({{0,100,0},{0,200,0},{0,140,0}});
    selected = {0,1,2};
    viewer::TreeDepthOrder(bounds).sort(selected, {0,250,0}, {0,-1,0});
    require(selected == std::vector<std::size_t>({1,2,0}), "Aerial view did not use vertical camera depth");
    bounds.resize(10000);
    bounds[9999] = {{0,0,-10},{0,0,-10}};
    bounds[55] = {{0,0,-100},{0,0,-100}};
    selected = {55,9999};
    viewer::TreeDepthOrder(bounds).sort(selected, {0,0,0}, {0,0,-1});
    require(selected == std::vector<std::size_t>({9999,55}), "Ordering lost original indices from a visibility subset");
}
void compareWithScalarOrder() {
    std::vector<viewer::VisibilityBounds> bounds;
    for (int band = 0; band < 128; ++band) {
        const float edge = 8.f * band;
        for (const float x : {std::nextafter(edge, -1.f), edge, std::nextafter(edge, 2000.f)}) {
            const glm::vec3 point{x, float(band % 7), float(band * 3)};
            bounds.push_back({point, point});
        }
    }
    std::mt19937 rng(173);
    std::uniform_real_distribution<float> position(-1500, 1500);
    for (int i = 0; i < 2048; ++i) {
        const glm::vec3 base(position(rng), position(rng), position(rng));
        bounds.push_back({base, base + glm::vec3(3.2f, 17.1f, 9.5f)});
    }
    viewer::TreeDepthOrder order(bounds);
    std::vector<std::size_t> ids(bounds.size());
    std::iota(ids.begin(), ids.end(), 0);
    const auto check = [&](glm::vec3 eye, glm::vec3 forward, std::size_t count) {
        std::shuffle(ids.begin(), ids.end(), rng);
        std::vector<std::size_t> actual(ids.begin(), ids.begin() + count);
        auto expected = actual;
        const auto band = [&](std::size_t index) {
            const auto& box = bounds[index];
            const auto center = box.minimum * .5f + box.maximum * .5f;
            return std::clamp(int(glm::dot(center - eye, forward) / 8.f), 0, 127);
        };
        std::stable_sort(expected.begin(), expected.end(), [&](auto a, auto b) { return band(a) < band(b); });
        order.sort(actual, eye, forward);
        require(actual == expected, "Tree order differs from scalar depth bands or changed equal-band ties");
    };
    check({0,0,0}, {1,0,0}, ids.size());
    for (std::size_t tail = 0; tail < 4; ++tail) {
        check({52,14,-109}, glm::normalize(glm::vec3(2,-1,-3)), 1024 + tail);
        check({14,300,75}, {0,-1,0}, 4 + tail);
    }
}
} // namespace

int main() {
    try { stableBands(); cameraFramesAndSubset(); compareWithScalarOrder(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    std::cout << "Tree depth bands preserve candidates and stable ties across camera frames\n";
}
