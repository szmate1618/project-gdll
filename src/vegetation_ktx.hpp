#pragma once
#include "prepared_vegetation.hpp"
#include <functional>
#include <ktx.h>

namespace viewer {
constexpr unsigned vegetationBC1 = 132; // VK_FORMAT_BC1_RGB_SRGB_BLOCK, opaque.
constexpr unsigned vegetationBC3 = 138; // VK_FORMAT_BC3_SRGB_BLOCK, including alpha.
constexpr unsigned vegetationFormat(VegetationTexture kind) {
    return kind==VegetationTexture::CropTop || kind==VegetationTexture::ScrubTop ? vegetationBC1 : vegetationBC3;
}
constexpr unsigned vegetationBlockBytes(VegetationTexture kind) {
    return vegetationFormat(kind)==vegetationBC1 ? 8 : 16;
}
unsigned vegetationLevels(int width, int height);
using MipConsumer = std::function<void(int,int,int,const std::uint8_t*,std::size_t)>;
// The consumer borrows each verified mip level until this call returns.
void readVegetationKtx(const PreparedImage& source, const MipConsumer& consume);
} // namespace viewer
