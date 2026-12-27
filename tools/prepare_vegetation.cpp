// CPU-only preparation. No GL context or driver-specific compressor is needed.
#include "vegetation_ktx.hpp"
#include "vegetation_palette.hpp"
#include "file_fingerprint.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#define STB_DXT_IMPLEMENTATION
#include <stb_dxt.h>
#define STB_IMAGE_RESIZE_IMPLEMENTATION
#include <deprecated/stb_image_resize2.h>

namespace {
using namespace viewer;
namespace fs=std::filesystem;
using Bytes=std::vector<std::uint8_t>;

Bytes compress(const ImageData& image, VegetationTexture kind) {
    const auto w=image.width,h=image.height;
    const auto blockSize=vegetationBlockBytes(kind);
    Bytes result(std::size_t((w+3)/4)*((h+3)/4)*blockSize);
    auto* out=result.data();
    for (int y=0;y<h;y+=4) for (int x=0;x<w;x+=4) {
        std::uint8_t block[64];
        for (int dy=0;dy<4;++dy) for (int dx=0;dx<4;++dx) {
            // Replicate the edge for the final partial block, including 1x1.
            const auto offset=4*(std::min(h-1,y+dy)*w+std::min(w-1,x+dx));
            std::memcpy(block+4*(dy*4+dx),image.rgba.data()+offset,4);
        }
        stb_compress_dxt_block(out,block,vegetationFormat(kind)==vegetationBC3,STB_DXT_HIGHQUAL);
        out+=blockSize;
    }
    return result;
}

void check(ktx_error_code_e code) {
    if (code!=KTX_SUCCESS) throw std::runtime_error(ktxErrorString(code));
}
void bake(const ImageData& source, const fs::path& path, VegetationTexture kind) {
    if (source.width<1 || source.width>4096 || source.height<1 || source.height>4096 ||
        source.rgba.size()!=std::size_t(source.width)*source.height*4) throw std::runtime_error("Bad source texture");
    ktxTextureCreateInfo info{};
    info.vkFormat=vegetationFormat(kind);
    info.baseWidth=source.width; info.baseHeight=source.height; info.baseDepth=1;
    info.numDimensions=2; info.numLevels=vegetationLevels(source.width,source.height);
    info.numLayers=1; info.numFaces=1;
    ktxTexture2* raw=nullptr;
    check(ktxTexture2_Create(&info,KTX_TEXTURE_CREATE_ALLOC_STORAGE,&raw));
    std::unique_ptr<ktxTexture2,decltype(&ktxTexture2_Destroy)> texture(raw,ktxTexture2_Destroy);
    ImageData previous;
    std::vector<Bytes> levels;
    for (unsigned l=0;l<info.numLevels;++l) {
        if (l==0) levels.push_back(compress(source,kind));
        else {
            ImageData mip{std::max(1,source.width>>l),std::max(1,source.height>>l),{}};
            mip.rgba.resize(mip.width*mip.height*4);
            // Match the pre-compression GL mip chain. Filter sRGB in linear
            // space and average alpha coverage independently at each level.
            const auto& input = l==1 ? source : previous;
            if (!stbir_resize(input.rgba.data(),input.width,input.height,0,
                              mip.rgba.data(),mip.width,mip.height,0,STBIR_RGBA_PM,
                              STBIR_TYPE_UINT8_SRGB,STBIR_EDGE_CLAMP,STBIR_FILTER_BOX))
                throw std::runtime_error("Cannot resize texture");
            levels.push_back(compress(mip,kind));
            previous=std::move(mip);
        }
        check(ktxTexture_SetImageFromMemory(ktxTexture(raw),l,0,0,levels.back().data(),levels.back().size()));
    }
    check(ktxTexture2_DeflateZstd(raw,3));
    ktx_uint8_t* file=nullptr; ktx_size_t size=0;
    check(ktxTexture2_WriteToMemory(raw,&file,&size));
    std::unique_ptr<ktx_uint8_t,decltype(&std::free)> encoded(file,std::free);
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(file),size);
    out.close();
    if (!out) throw std::runtime_error("Failed to write KTX2");
    readVegetationKtx({{},path,fileSha256(path),source.width,source.height,kind},
        [&](int l,int,int,const std::uint8_t* data,std::size_t n) {
            if (n!=levels.at(l).size() || std::memcmp(data,levels[l].data(),n))
                throw std::runtime_error("Block data changed during KTX2 round trip");
        });
}
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    try {
        if (argc!=4) throw std::runtime_error("Usage: prepare_vegetation KIND SOURCE NEW_STAGING_DIRECTORY");
        const auto kind=fs::path(argv[1]).u8string();
        const fs::path source=argv[2],directory=argv[3];
        if (!fs::create_directory(directory)) throw std::runtime_error("Need a fresh staging directory");
        const auto digest=fileSha256(source);
        const auto asset=loadVegetationAsset(kind,source,false,kind!="dry");
        if (asset.model.images.empty() || !asset.model.warnings.empty())
            throw std::runtime_error("Expected a complete vegetation asset with textures");
        const auto textureKind=vegetationTextureKind(asset);
        const auto paint=vegetationPaint(asset);
        for (std::size_t i=0;i<asset.model.images.size();++i)
            bake(paintedVegetation(asset.model.images[i],paint),directory/(std::to_string(i)+".ktx2"),textureKind);
        writeVegetationMetadata(asset,directory,digest);
        const auto format=vegetationFormat(textureKind)==vegetationBC1 ? "BC1" : "BC3";
        std::cout<<source<<"  "<<asset.model.images.size()<<" "<<format<<" textures verified\n";
        return 0;
    } catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
