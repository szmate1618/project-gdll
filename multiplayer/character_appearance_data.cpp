#include "character_appearance_data.hpp"
#include <algorithm>
#include <stdexcept>

namespace multiplayer {
void validateCharacterAppearanceChunk(const CharacterAppearanceChunk& chunk) {
    if (!chunk.totalBytes) {
        if (!chunk.player || chunk.offset || !chunk.bytes.empty()) throw std::runtime_error("Invalid character appearance removal");
        return;
    }
    if (chunk.totalBytes > maxCharacterAppearanceBytes || chunk.offset >= chunk.totalBytes ||
        chunk.offset % characterAppearanceChunkBytes ||
        chunk.bytes.size() != std::min(characterAppearanceChunkBytes, std::size_t(chunk.totalBytes - chunk.offset)))
        throw std::runtime_error("Invalid character appearance chunk");
}
namespace {
std::vector<std::uint8_t> encodeTexture(const std::vector<std::uint8_t>& pixels) {
    if (pixels.size() != characterTextureBytes) throw std::runtime_error("Invalid character texture dimensions");
    std::vector<std::uint8_t> runs{1};
    for (std::size_t pixel = 0; pixel < pixels.size() / 3;) {
        const auto start = pixel++;
        while (pixel - start < 65535 && pixel < pixels.size() / 3 &&
               std::equal(pixels.begin() + start * 3, pixels.begin() + start * 3 + 3, pixels.begin() + pixel * 3)) ++pixel;
        const auto count = pixel - start;
        runs.push_back(std::uint8_t(count)); runs.push_back(std::uint8_t(count >> 8));
        runs.insert(runs.end(), pixels.begin() + start * 3, pixels.begin() + start * 3 + 3);
        if (runs.size() >= maxCharacterTextureBytes) {
            std::vector<std::uint8_t> raw{0}; raw.insert(raw.end(), pixels.begin(), pixels.end()); return raw;
        }
    }
    return runs;
}
// Prefix 2 describes a dressed character. Each slot contains a stable style
// name (empty for bare) and exactly the RGB channels defined by that style.
// The remaining bytes retain the raw (0) or lossless RLE (1) texture format.
void readAppearance(const std::vector<std::uint8_t>& bytes, CharacterAppearance* result) {
    if (bytes.empty() || bytes.size() > maxCharacterAppearanceBytes) throw std::runtime_error("Invalid character appearance size");
    std::size_t at=0;
    if (bytes[0]==2) {
        ++at;
        auto dye=[&] {
            if (bytes.size()-at<3) throw std::runtime_error("Missing character dye");
            viewer::Dye value{bytes[at],bytes[at+1],bytes[at+2],255};
            at+=3;
            return value;
        };
        const auto base=dye(),ink=dye();
        viewer::CharacterOutfit outfit;
        for (std::size_t i=0;i<viewer::clothingSlots;++i) {
            if (at==bytes.size()) throw std::runtime_error("Missing clothing slot");
            const auto length=bytes[at++];
            if (!length) continue;
            if (length>maxClothingIdBytes || length>bytes.size()-at) throw std::runtime_error("Invalid clothing ID");
            const auto* style=viewer::clothingStyle({reinterpret_cast<const char*>(bytes.data()+at),length});
            if (!style || std::size_t(style->slot)!=i) throw std::runtime_error("Unknown or misplaced clothing");
            at+=length;
            auto& item=outfit.slots[i];
            item=viewer::ClothingItem(*style);
            for (int c=0;c<style->channels();++c) item.colors[c]=dye();
        }
        if (result) { result->base=base; result->ink=ink; result->outfit=outfit; }
    }
    if (at==bytes.size() || bytes.size()-at>maxCharacterTextureBytes) throw std::runtime_error("Invalid texture size");
    const auto encoding=bytes[at++];
    if (encoding == 0) {
        if (bytes.size()-at != characterTextureBytes) throw std::runtime_error("Invalid raw character texture size");
        if (result) result->rgb.assign(bytes.begin() + at, bytes.end());
    } else if (encoding == 1) {
        if ((bytes.size() - at) % 5) throw std::runtime_error("Truncated character texture run");
        std::size_t remaining=characterTextureBytes/3;
        if (result) result->rgb.reserve(characterTextureBytes);
        for (std::size_t i = at; i < bytes.size(); i += 5) {
            const auto count = unsigned(bytes[i]) | (unsigned(bytes[i + 1]) << 8);
            if (!count || count > remaining)
                throw std::runtime_error("Invalid character texture run length");
            remaining-=count;
            if (result) for (unsigned pixel = 0; pixel < count; ++pixel)
                result->rgb.insert(result->rgb.end(), bytes.begin() + i + 2, bytes.begin() + i + 5);
        }
        if (remaining) throw std::runtime_error("Incomplete character texture");
    } else throw std::runtime_error("Unknown character texture encoding");
}
} // namespace
std::vector<std::uint8_t> encodeCharacterAppearance(const CharacterAppearance& appearance) {
    auto texture=encodeTexture(appearance.rgb);
    if (!appearance.outfit) return texture;
    std::vector<std::uint8_t> data{2};
    const auto dye=[&](const viewer::Dye& color) { data.insert(data.end(),color.begin(),color.begin()+3); };
    dye(appearance.base); dye(appearance.ink);
    for (std::size_t i=0;i<viewer::clothingSlots;++i) {
        const auto& item=appearance.outfit->slots[i];
        if (!item.style) { data.push_back(0); continue; }
        const auto id=item.style->id;
        if (id.empty() || id.size()>maxClothingIdBytes || std::size_t(item.style->slot)!=i)
            throw std::runtime_error("Invalid clothing style");
        data.push_back(static_cast<std::uint8_t>(id.size()));
        data.insert(data.end(),id.begin(),id.end());
        for (int c=0;c<item.style->channels();++c) dye(item.colors[c]);
    }
    data.insert(data.end(),texture.begin(),texture.end());
    return data;
}
void validateCharacterAppearance(const std::vector<std::uint8_t>& bytes) { readAppearance(bytes,nullptr); }
CharacterAppearance decodeCharacterAppearance(const std::vector<std::uint8_t>& bytes) {
    CharacterAppearance result;
    readAppearance(bytes,&result);
    return result;
}
} // namespace multiplayer
