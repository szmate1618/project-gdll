#include "vegetation_ktx.hpp"
#include "file_fingerprint.hpp"
#include <algorithm>
#include <fstream>
#include <memory>
#include <stdexcept>

namespace viewer {
unsigned vegetationLevels(int width, int height) {
    unsigned levels=1;
    for (int n=std::max(width,height); n>1; n/=2) ++levels;
    return levels;
}
void readVegetationKtx(const PreparedImage& source, const MipConsumer& consume) {
    const auto check = [&](bool ok) {
        if (!ok) throw std::runtime_error("Invalid vegetation KTX2 texture: "+source.ktx.string());
    };
    const int w=source.width, h=source.height;
    check(w>0 && w<=4096 && h>0 && h<=4096);
    const auto levels=vegetationLevels(w,h);
    const auto levelBytes = [&](unsigned l) {
        return std::size_t((std::max(1,w>>l)+3)/4)*((std::max(1,h>>l)+3)/4)*vegetationBlockBytes(source.kind);
    };
    std::size_t payload=0;
    for (unsigned l=0;l<levels;++l) payload+=levelBytes(l);
    std::ifstream input(source.ktx, std::ios::binary|std::ios::ate);
    const auto length=input.tellg();
    check(length>0 && std::size_t(length)<=2*payload+65536);
    std::string bytes(static_cast<std::size_t>(length),'\0');
    check(bool(input.seekg(0).read(bytes.data(),length)) && dataSha256(bytes)==source.digest);
    ktxTexture2* raw=nullptr;
    check(ktxTexture2_CreateFromMemory(reinterpret_cast<const ktx_uint8_t*>(bytes.data()),bytes.size(),
        KTX_TEXTURE_CREATE_NO_FLAGS,&raw)==KTX_SUCCESS);
    std::unique_ptr<ktxTexture2,decltype(&ktxTexture2_Destroy)> texture(raw,ktxTexture2_Destroy);
    auto* base=ktxTexture(raw);
    check(raw->vkFormat==vegetationFormat(source.kind) && raw->baseWidth==unsigned(w) && raw->baseHeight==unsigned(h) &&
          raw->numDimensions==2 && !raw->isArray && !raw->isCubemap && raw->numLevels==levels &&
          !raw->generateMipmaps && raw->supercompressionScheme==KTX_SS_ZSTD &&
          ktxTexture_GetDataSizeUncompressed(base)==payload);
    check(ktxTexture_LoadImageData(base,nullptr,0)==KTX_SUCCESS && raw->dataSize==payload);
    std::vector<ktx_size_t> offsets(levels);
    for (unsigned l=0;l<levels;++l) {
        auto n=levelBytes(l);
        check(ktxTexture2_GetImageOffset(raw,l,0,0,&offsets[l])==KTX_SUCCESS &&
              ktxTexture_GetImageSize(base,l)==n && offsets[l]<=payload-n);
    }
    for (unsigned l=0;l<levels;++l)
        consume(l,std::max(1,w>>l),std::max(1,h>>l),raw->pData+offsets[l],ktxTexture_GetImageSize(base,l));
}
} // namespace viewer
