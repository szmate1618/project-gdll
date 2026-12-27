#include "vegetation_palette.hpp"
#include "crop_layer.hpp"
#include "prepared_vegetation.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace viewer {
PlantPaint cropPaint(Crop crop, bool canopy) {
    switch (crop) {
    case Crop::Maize: return {Plant::Maize, canopy};
    case Crop::Sunflower: return {Plant::Sunflower, canopy};
    case Crop::Wheat: return {Plant::Wheat, canopy};
    case Crop::Reedbed: return {Plant::Reed, canopy};
    case Crop::Hedge: return {Plant::Hedge, canopy};
    case Crop::Scrub: return {Plant::Shrub, canopy};
    case Crop::Count: break;
    }
    throw std::invalid_argument("Unknown crop palette");
}

PlantPaint vegetationPaint(const TreeAsset& asset) {
    // In-memory cards have no source atlas. Their RGB is already authored.
    if (asset.path.empty()) return {};
    const auto kind = vegetationTextureKind(asset);
    if (kind == VegetationTexture::ScrubTop) return {Plant::Shrub, true};
    if (kind != VegetationTexture::Original) {
        const auto stem = asset.path.stem().u8string();
        const bool top = kind == VegetationTexture::CropTop;
        for (std::size_t i = 0; i < cropCount; ++i)
            if (stem == std::string(cropNames[i]) + (top ? "_top" : ""))
                return cropPaint(static_cast<Crop>(i), top);
        return {};
    }
    if (asset.id == "forest_volume") return {Plant::Forest, true};
    if (asset.id == "forest_shrub") return {Plant::Shrub};
    if (!asset.matchCanopyColor) return {Plant::Wood};
    return {asset.id == "pine" ? Plant::Pine : Plant::Broadleaf};
}

namespace {
using RGB = glm::vec3;
// The colours below are linear reflectances before dynamic light and canopy
// matching. Keep straw, flower centres and dry reed plumes distinct from leaves.
RGB pigment(Plant plant, RGB detail, RGB broad, float top) {
    const bool fine = plant == Plant::Wheat || plant == Plant::Sunflower || plant == Plant::Reed;
    const RGB tone = glm::mix(detail, broad, fine ? .48f : .76f);
    const float y = glm::dot(tone, RGB(.2126f,.7152f,.0722f));
    const auto ramp = [y](RGB low, RGB mid, RGB high, float peak) {
        const auto body = glm::mix(low, mid, glm::smoothstep(.0f, .43f*peak, y));
        return glm::mix(body, high, glm::smoothstep(.37f*peak, peak, y));
    };
    RGB paint;
    switch (plant) {
    case Plant::Wood:
        paint = ramp({.015f,.014f,.016f}, {.115f,.079f,.045f}, {.34f,.23f,.16f}, .35f);
        break;
    case Plant::Broadleaf:
    case Plant::Pine: {
        const bool pine = plant == Plant::Pine;
        paint = pine ? ramp({.021f,.043f,.042f}, {.103f,.162f,.088f}, {.30f,.39f,.136f}, .32f)
                     : ramp({.026f,.055f,.054f}, {.133f,.23f,.108f}, {.48f,.53f,.146f}, .42f);
        // Keep the neutral and ochre branches visible through green crowns.
        const float green = glm::smoothstep(-.012f,.026f,tone.g-tone.r);
        paint = glm::mix(RGB(.91f,.89f,.74f)*y, paint, green);
        paint *= RGB(1.04f,.86f,1.05f);
        break;
    }
    case Plant::Forest:
        paint = ramp({.010f,.023f,.024f}, {.045f,.086f,.050f}, {.179f,.217f,.066f}, .16f);
        break;
    case Plant::Shrub:
        paint = ramp({.013f,.033f,.036f}, {.064f,.113f,.058f}, {.191f,.244f,.079f}, .32f);
        break;
    case Plant::Wheat:
        paint = ramp({.039f,.039f,.025f}, {.24f,.176f,.082f}, {.69f,.496f,.209f}, .56f);
        paint *= RGB(1.f,1.21f,1.56f);
        paint *= .61f + .91f*detail.r;
        break;
    case Plant::Hedge:
        paint = ramp({.014f,.035f,.040f}, {.052f,.104f,.069f}, {.25f,.31f,.10f}, .235f);
        break;
    case Plant::Sunflower:
    case Plant::Reed:
    case Plant::Maize: {
        paint = ramp({.015f,.035f,.036f}, {.075f,.155f,.078f}, {.304f,.366f,.101f}, .35f);
        if (plant == Plant::Sunflower) {
            const float petals = glm::smoothstep(.013f,.107f,tone.r-tone.g);
            const auto gold = glm::mix(RGB(.102f,.041f,.009f), RGB(.92f,.51f,.076f),
                                       glm::smoothstep(.08f,.50f,tone.r));
            paint = glm::mix(paint, gold, petals);
            const float disk = glm::smoothstep(.004f,.041f,detail.r-detail.g) *
                               (1.f-glm::smoothstep(.10f,.26f,detail.r));
            paint = glm::mix(paint, RGB(.063f,.027f,.009f), disk);
        } else {
            const bool reed = plant == Plant::Reed;
            float straw = glm::smoothstep(-.052f,.056f,tone.r-tone.g)*glm::smoothstep(.065f,.32f,y);
            if (reed) straw = std::max(straw,glm::smoothstep(.18f,.51f,y));
            const RGB plume = reed ? RGB(.86f,.69f,.45f) : RGB(.74f,.60f,.26f);
            paint = glm::mix(paint, plume * (.34f + .98f*detail.r), straw);
        }
        break;
    }
    case Plant::None: return detail;
    }
    return glm::mix(paint,detail,fine ? .21f : .10f)*glm::mix(RGB(.64f,.82f,1.f),RGB(1.08f,1.05f,.95f),top);
}

const auto linear = [] {
    std::array<float,256> result{};
    for (int i=0;i<256;++i) {
        const float s=i/255.f;
        result[i]=s<=.04045f ? s/12.92f : std::pow((s+.055f)/1.055f,2.4f);
    }
    return result;
}();
const auto srgb = [] {
    std::array<std::uint8_t,4097> result{};
    for (int i=0;i<=4096;++i) {
        const float v=i/4096.f;
        result[i]=std::uint8_t(.5f+255.f*(v<=.0031308f ? 12.92f*v : 1.055f*std::pow(v,1.f/2.4f)-.055f));
    }
    return result;
}();
}

ImageData paintedVegetation(const ImageData& source, PlantPaint paint) {
    if (paint.plant==Plant::None) return source;
    const int w=source.width, h=source.height;
    if (w<1 || h<1 || w>4096 || h>4096 || source.rgba.size()!=std::size_t(w)*h*4)
        throw std::invalid_argument("Invalid vegetation pixels");
    ImageData out=source;
    // Make a small coverage-weighted colour map. Interpolate the four
    // adjacent cells so their boundaries never form a grid on the leaves.
    const int step=std::clamp(std::max(w,h)/144,2,12);
    const int columns=(w+step-1)/step, rows=(h+step-1)/step;
    std::vector<glm::vec4> cells(columns*rows,glm::vec4(0));
    const auto rgb = [](const std::uint8_t* p) { return RGB(linear[p[0]],linear[p[1]],linear[p[2]]); };
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
        const auto* p=&source.rgba[4*(y*w+x)];
        cells[(y/step)*columns+x/step]+=glm::vec4(rgb(p),1)*float(p[3]);
    }
    const auto cell = [&](int x,int y) {
        return cells[std::clamp(y,0,rows-1)*columns+std::clamp(x,0,columns-1)];
    };
    const bool vertical = !paint.canopy && (paint.plant == Plant::Maize || paint.plant == Plant::Sunflower ||
                          paint.plant == Plant::Wheat || paint.plant == Plant::Reed || paint.plant == Plant::Hedge);
    for (int y=0;y<h;++y) {
        const float top=vertical ? 1.f-glm::smoothstep(.07f,.88f,(y+.5f)/h) : .77f;
        const float v=(y+.5f)/step-.5f;
        const int j=int(std::floor(v));
        for (int x=0;x<w;++x) {
            const float u=(x+.5f)/step-.5f;
            const int i=int(std::floor(u));
            const auto broad=glm::mix(glm::mix(cell(i,j),cell(i+1,j),u-i),
                                      glm::mix(cell(i,j+1),cell(i+1,j+1),u-i),v-j);
            if (broad.w<=0) continue;
            auto* p=&out.rgba[4*(y*w+x)];
            const RGB color=pigment(paint.plant,rgb(p),RGB(broad)/broad.w,top);
            for (int c=0;c<3;++c) p[c]=srgb[int(glm::clamp(color[c],0.f,1.f)*4096.f+.5f)];
        }
    }
    return out;
}
} // namespace viewer
