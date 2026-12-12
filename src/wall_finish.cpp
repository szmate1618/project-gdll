#include "wall_finish.hpp"
#include "surface_noise.hpp"

#include <algorithm>
#include <iterator>

namespace viewer {
namespace {
constexpr glm::u8vec3 plaster[] = {
    {209,192,157}, {222,211,183}, {193,176,139}, {221,183,113}, {205,153,95},
    {200,137,104}, {221,170,135}, {168,176,140}, {149,166,146}, {153,161,165},
    {175,171,160}, {213,208,198}, {229,224,208}, {184,156,132}
};
constexpr glm::u8vec3 panels[] = {
    {173,169,154}, {185,180,167}, {182,160,119}, {148,157,159}, {197,189,170}
};
constexpr glm::u8vec3 cladding[] = {
    {139,151,161}, {101,122,143}, {159,162,154}, {141,151,137}, {187,181,165}
};
constexpr glm::u8vec3 blocks[] = {
    {132,125,109}, {145,144,133}, {112,114,110}, {144,116,91}
};

// Eight stretchers per row, with slightly rough mortar and a light lip
// above the recessed joint. Baking the joints lets the mips filter them.
float blockFace(int x, int y, float grit) {
    const int row = y / 32;
    x += (row & 1) * 32;
    const float u = (x % 64) + .5f, v = (y % 32) + .5f;
    const float edge = std::min({u, 64.f-u, v, 32.f-v}) + grit * .8f;
    const float face = .53f + .18f * (surface::randomAt(x / 64, row, 8, 16) - .5f);
    const float bevel = v > 16.f ? .07f : -.09f;
    return glm::mix(.29f, face + bevel * (1.f - glm::smoothstep(1.f, 2.7f, edge)),
                    glm::smoothstep(.65f, 1.65f, edge));
}
} // namespace

WallPaint wallPaint(std::string_view type, std::uint32_t seed) {
    if (type == "apartments" || type == "dormitory")
        return {WallFinish::Panels, panels[seed % std::size(panels)]};
    if (type == "industrial" || type == "warehouse")
        return {WallFinish::Cladding, cladding[seed % std::size(cladding)]};
    if (type == "garage" || type == "garages")
        return {WallFinish::Blocks, blocks[seed % std::size(blocks)]};
    return {WallFinish::Plaster, plaster[seed % std::size(plaster)]};
}

ImageData wallPattern() {
    // One linear, repeating tile for every detailed facade. Sampled at two
    // different world scales so the weathering doesn't repeat with the blocks.
    constexpr int size = 512;
    ImageData image;
    image.width = image.height = size;
    image.rgba.resize(size * size * 4);
    using surface::noise;
    for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
        const float grit = surface::randomAt(x, y, size) - .5f;
        const float grain = .5f + .64f * grit + .29f * (noise(x,y,size,128) - .5f)
                                + .14f * (noise(x,y,size,64) - .5f);
        const float patches = .42f * noise(x,y,size,4) + .26f * noise(x+97,y+57,size,8)
                            + .16f * noise(x+11,y+131,size,16) + .10f * noise(x,y,size,32)
                            + .06f * noise(x+39,y+71,size,128);
        const float streaks = .50f * noise(x,y,size,128,4) + .30f * noise(x+23,y+53,size,256,16)
                            + .20f * noise(x+45,y+121,size,32,4);
        const glm::vec4 sample(grain, patches, blockFace(x,y,grit), streaks);
        const auto bytes = glm::u8vec4(glm::clamp(sample, 0.f, 1.f) * 255.f + .5f);
        for (int i = 0; i < 4; ++i) image.rgba[(y * size + x) * 4 + i] = bytes[i];
    }
    return image;
}

} // namespace viewer
