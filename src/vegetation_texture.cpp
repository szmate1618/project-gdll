#include "prepared_vegetation.hpp"
#include <stb_image.h>
#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include <deprecated/stb_image_resize2.h>
#include <algorithm>
#include <memory>
#include <stdexcept>

namespace viewer {
namespace {
glm::ivec2 sourceSize(const std::filesystem::path& path) {
    glm::ivec2 size;
    int channels;
    if (!stbi_info(path.u8string().c_str(), &size.x, &size.y, &channels) ||
        size.x<1 || size.y<1 || size.x>4096 || size.y>4096)
        throw std::runtime_error("Invalid vegetation texture: "+path.string());
    return size;
}

glm::ivec2 textureSize(glm::ivec2 size, VegetationTexture kind) {
    if (kind==VegetationTexture::Original || size.x<2 || size.y<2) return size;
    size /= 2;
    if (kind==VegetationTexture::CropTop) {
        // A 627px repeating BC1 roof loses the last row and column of its
        // 9px mip on some GPUs. Keep full blocks down to the 4px level.
        const auto nearestPowerOfTwo = [](int n) {
            int p = 1;
            while (2*p <= n) p *= 2;
            return n-p <= 2*p-n ? p : 2*p;
        };
        size = {nearestPowerOfTwo(size.x), nearestPowerOfTwo(size.y)};
    }
    return size;
}

// Start the crop mip chain one level down. Weight by coverage so transparent
// texels around the leaves don't darken the edges of the cutout.
void downsample(const unsigned char* pixels, int stride, ImageData& result) {
    result.rgba.reserve(result.width*result.height*4);
    for (int y=0; y<result.height; ++y) {
        for (int x=0; x<result.width; ++x) {
            const auto* p = pixels+8*(y*stride+x);
            const auto* q = p+4*stride;
            const int a = p[3]+p[7]+q[3]+q[7];
            for (int c=0; c<3; ++c) {
                const int sum = p[c]*p[3]+p[c+4]*p[7]+q[c]*q[3]+q[c+4]*q[7];
                result.rgba.push_back(a ? (sum+a/2)/a : 0);
            }
            result.rgba.push_back((a+2)/4);
        }
    }
}
} // namespace

VegetationTexture vegetationTextureKind(const TreeAsset& asset) {
    // Tree manifests can use arbitrary IDs, including the names of crop roles.
    if (asset.path.extension()!=".png") return VegetationTexture::Original;
    if (asset.id=="crop_side") return VegetationTexture::CropSide;
    if (asset.id=="crop_top") return VegetationTexture::CropTop;
    if (asset.id=="scrub_top") return VegetationTexture::ScrubTop;
    return VegetationTexture::Original;
}

glm::ivec2 vegetationTextureSize(const std::filesystem::path& path, VegetationTexture kind) {
    return textureSize(sourceSize(path),kind);
}

ImageData loadVegetationTexture(const std::filesystem::path& path, VegetationTexture kind) {
    const auto source = sourceSize(path);
    glm::ivec2 decoded;
    int channels;
    std::unique_ptr<unsigned char,decltype(&stbi_image_free)> pixels(
        stbi_load(path.u8string().c_str(),&decoded.x,&decoded.y,&channels,4),stbi_image_free);
    if (!pixels || source!=decoded) throw std::runtime_error("Cannot decode vegetation texture: "+path.string());
    const auto size = textureSize(source,kind);
    ImageData result{size.x,size.y,{}};
    if (size==source) result.rgba.assign(pixels.get(),pixels.get()+size.x*size.y*4);
    else if (kind==VegetationTexture::CropTop) {
        // Resample the entire tile, keeping the repeat and row direction.
        result.rgba.resize(size.x*size.y*4);
        if (!stbir_resize(pixels.get(),source.x,source.y,0,result.rgba.data(),size.x,size.y,0,
                          STBIR_RGBA,STBIR_TYPE_UINT8,STBIR_EDGE_WRAP,STBIR_FILTER_BOX))
            throw std::runtime_error("Cannot resize crop canopy: "+path.string());
    } else downsample(pixels.get(),source.x,result);
    if (kind==VegetationTexture::ScrubTop) {
        // Warm the repeating forest roof and lift its dark areas to match the shrub atlas.
        auto& rgba = result.rgba;
        for (std::size_t p=0; p<rgba.size(); p+=4) {
            rgba[p]   = std::min(255,36+int(1.16f*rgba[p]));
            rgba[p+1] = std::min(255,34+int(1.04f*rgba[p+1]));
            rgba[p+2] = 19+int(.80f*rgba[p+2]);
        }
    }
    return result;
}
} // namespace viewer
