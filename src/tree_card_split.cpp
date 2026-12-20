#include "tree_card_split.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace viewer {
namespace {
using Polygon = std::vector<glm::vec2>;

struct Card {
    Vertex origin;
    glm::vec3 du, dv;
    bool upright, forward;
    int width, height, lastFoliage;
    std::vector<int> left, right;
    glm::vec2 uvSize{1};

    void append(Primitive& mesh, const Polygon& polygon) const {
        const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        for (auto uv : polygon) {
            auto vertex = origin;
            vertex.uv = origin.uv + uv*uvSize;
            vertex.position += du*uv.x + dv*uv.y;
            mesh.vertices.push_back(vertex);
        }
        // Clipping preserves convexity and UV winding.
        for (std::uint32_t i=2; i<polygon.size(); ++i) {
            mesh.indices.push_back(first);
            mesh.indices.push_back(first + (forward ? i-1 : i));
            mesh.indices.push_back(first + (forward ? i : i-1));
        }
    }
};

void scanMask(Card& card, const ImageData& image, glm::ivec2 start, int inkAlpha) {
    card.left.assign(card.height,card.width);
    card.right.assign(card.height,-1);
    for (int y=0;y<card.height;++y) for (int x=0;x<card.width;++x) {
        const auto offset=(static_cast<std::size_t>(start.y+y)*image.width+start.x+x)*4;
        const auto* pixel=&image.rgba[offset];
        if (pixel[3]<inkAlpha) continue;
        card.left[y]=std::min(card.left[y],x); card.right[y]=std::max(card.right[y],x);
        // Strong foliage green, rather than weak green/moss on the root bark.
        if (pixel[3]>=16 && pixel[1]>pixel[0]*1.15f && pixel[1]>pixel[2]*1.15f &&
            int(pixel[1])-pixel[0]>=10) card.lastFoliage=y;
    }
}

std::optional<Card> analyze(const Model& model, const Primitive& card, bool includeTops) {
    if (card.vertices.size()!=4 || card.indices.size()!=6 || card.material<0 ||
        static_cast<std::size_t>(card.material)>=model.materials.size()) return std::nullopt;
    const auto& material=model.materials[card.material];
    if (material.alphaMode!="MASK" || material.baseColorTexture<0 ||
        static_cast<std::size_t>(material.baseColorTexture)>=model.textures.size()) return std::nullopt;
    const auto imageIndex=model.textures[material.baseColorTexture].image;
    if (imageIndex<0 || static_cast<std::size_t>(imageIndex)>=model.images.size()) return std::nullopt;
    const auto& image=model.images[imageIndex];
    if (image.width<32 || image.height<32 ||
        image.rgba.size()!=static_cast<std::size_t>(image.width)*image.height*4) return std::nullopt;
    std::array<const Vertex*,4> corners{}; // UV (0,0), (1,0), (0,1), (1,1)
    for (const auto& v:card.vertices) {
        const int u=v.uv.x>.5f, t=v.uv.y>.5f;
        if (glm::length(v.uv-glm::vec2(u,t))>1e-5f || corners[u+2*t]) return std::nullopt;
        corners[u+2*t]=&v;
    }
    for (const auto* corner:corners) if (!corner) return std::nullopt;
    const auto origin=corners[0]->position;
    const auto du=corners[1]->position-origin, dv=corners[2]->position-origin;
    const bool upright = dv.y < -1e-5f && std::abs(dv.x)+std::abs(dv.z) <= 1e-5f;
    if (std::abs(du.y)>1e-5f || (!upright && (!includeTops || std::abs(dv.y)>1e-5f)) ||
        glm::length(du)<1e-5f || glm::length(corners[3]->position-origin-du-dv)>1e-5f)
        return std::nullopt;
    // Keep affine attributes: retriangulation must not change color/normal.
    for (const auto* v:corners)
        if (glm::length(v->normal-corners[0]->normal)>1e-5f ||
            glm::length(v->color-corners[0]->color)>1e-5f) return std::nullopt;
    const float opacity=material.baseColor.a*corners[0]->color.a;
    if (!std::isfinite(opacity) || opacity<=0 || material.alphaCutoff<=0) return std::nullopt;
    // Ignore isolated compression/paint residue far below the alpha test. Never
    // exclude a source texel that can itself pass the material cutoff.
    const int inkAlpha=static_cast<int>(std::clamp(std::ceil(material.alphaCutoff/opacity*255.f),1.f,16.f));
    const auto cross=glm::cross(card.vertices.at(card.indices[1]).position-card.vertices.at(card.indices[0]).position,
                                card.vertices.at(card.indices[2]).position-card.vertices.at(card.indices[0]).position);
    if (glm::length(cross)<1e-8f) return std::nullopt;
    Card result{*corners[0],du,dv,upright,glm::dot(glm::cross(du,dv),cross)>0,
                image.width,image.height,-1,{},{}};
    scanMask(result,image,{0,0},inkAlpha);
    if (result.lastFoliage<0) return std::nullopt;
    return result;
}

std::optional<TreeCardSplit> splitUpright(const Primitive& card, const Card& image) {
    const auto& left = image.left;
    const auto& right = image.right;
    const int overallLeft = *std::min_element(left.begin(),left.end());
    const int overallRight = *std::max_element(right.begin(),right.end());
    if (overallRight <= overallLeft) return std::nullopt;
    int lastWide=-1;
    for (int y=0;y<image.height;++y)
        if (right[y]-left[y]+1>(overallRight-overallLeft+1)*.25f) lastWide=y;
    // Four source texels protect bilinear sampling and the canopy/trunk seam.
    constexpr int guard=4;
    const int split=std::max(image.lastFoliage,lastWide)+1+guard;
    if (split<image.height/3 || split>=image.height*95/100) return std::nullopt;
    int trunkLeft=image.width,trunkRight=-1;
    for (int y=split-guard;y<image.height;++y) {
        trunkLeft=std::min(trunkLeft,left[y]);trunkRight=std::max(trunkRight,right[y]);
    }
    if (trunkRight<trunkLeft) return std::nullopt;
    const float u0=std::max(0,trunkLeft-guard)/float(image.width);
    const float u1=std::min(image.width,trunkRight+1+guard)/float(image.width);
    const float v=split/float(image.height);
    const float ratio=v+(1-v)*(u1-u0);
    if (ratio>.98f) return std::nullopt;
    TreeCardSplit result{card,v,{u0,u1},ratio};
    image.append(result.mesh, {{0,0},{1,0},{1,v},{0,v}});
    image.append(result.mesh, {{u0,v},{u1,v},{u1,1},{u0,1}});
    return result;
}

// A supporting line keeps every padded row endpoint on the inside. Test
// several slopes so the two steep sides of a pine can follow its silhouette.
struct Cut {
    glm::vec2 normal{};
    float limit = 0, saving = 0;
};

Polygon clip(const Polygon& polygon, const Cut& cut) {
    Polygon result;
    auto a = polygon.back();
    float da = glm::dot(a,cut.normal) - cut.limit;
    for (const auto b : polygon) {
        const float db = glm::dot(b,cut.normal) - cut.limit;
        if ((da < 0 && db > 0) || (da > 0 && db < 0))
            result.push_back(a + (b-a)*(da/(da-db)));
        if (db <= 0) result.push_back(b);
        a = b;
        da = db;
    }
    return result;
}

Polygon fitCorners(const Polygon& rectangle, const std::vector<glm::vec2>& edges, bool pine) {
    std::array<Cut,4> cuts{};
    const auto size = rectangle[2]-rectangle[0];
    for (std::size_t i=0; i<cuts.size(); ++i) {
        const auto corner = rectangle[i];
        const float sx = corner.x == rectangle[0].x ? -1.f : 1.f;
        const float sy = corner.y == rectangle[0].y ? -1.f : 1.f;
        for (const float slope : {.25f,.375f,.5f,.75f,1.f,1.5f,2.f,3.f,4.f}) {
            const glm::vec2 normal(sx*slope,sy);
            float limit = glm::dot(edges.front(),normal);
            for (const auto p : edges) limit = std::max(limit,glm::dot(p,normal));
            // Cut off only the empty triangle at this corner. Stop at
            // the adjacent corners even if the silhouette would allow more.
            const float distance = std::min({glm::dot(corner,normal)-limit,size.x*slope,size.y});
            if (distance <= 0) continue;
            const float saving = distance*distance/(2*slope);
            if (saving > cuts[i].saving) cuts[i] = {normal,limit,saving};
        }
    }
    std::sort(cuts.begin(),cuts.end(),[](const Cut& a,const Cut& b){ return a.saving>b.saving; });
    Polygon result = rectangle;
    for (int i=0; i<(pine ? 2 : 4); ++i) {
        if (cuts[i].saving < .01f*size.x*size.y) break;
        result = clip(result,cuts[i]);
    }
    return result;
}

struct Fit { Polygon rectangle, outline; };
Fit fitCard(const Card& card, int rows, bool pine) {
    // One texel at a 64-pixel mip, with at least the split's four-texel
    // guard. Keep the seam at the same V as the original trunk.
    const int guard = std::max(4,std::max(card.width,card.height)/64);
    const glm::vec2 scale(card.width,card.height);
    glm::vec2 lo(1), hi(0);
    std::vector<glm::vec2> edges;
    edges.reserve(4*rows);
    for (int y=0; y<rows; ++y) {
        if (card.left[y] > card.right[y]) continue;
        const glm::vec2 a = glm::vec2(std::max(0,card.left[y]-guard),std::max(0,y-guard))/scale;
        const glm::vec2 b = glm::vec2(std::min(card.width,card.right[y]+1+guard),std::min(rows,y+1+guard))/scale;
        lo = glm::min(lo,a);
        hi = glm::max(hi,b);
        edges.insert(edges.end(),{a,{b.x,a.y},b,{a.x,b.y}});
    }
    if (edges.empty()) return {};
    Polygon rectangle{lo,{hi.x,lo.y},hi,{lo.x,hi.y}};
    return {rectangle,fitCorners(rectangle,edges,pine)};
}

TreeCardRange appendFit(Primitive& mesh, const Card& card, const Polygon& polygon, TreeCardRange split) {
    const auto first = static_cast<std::uint32_t>(mesh.indices.size());
    card.append(mesh,polygon);
    // Reuse the split's exact trunk vertices, including its seam and roots.
    if (card.upright)
        for (unsigned i=0; i<6; ++i) mesh.indices.push_back(mesh.indices[split.first+6+i]);
    return {first,static_cast<std::uint32_t>(mesh.indices.size())-first};
}
} // namespace

std::optional<TreeCardSplit> splitTreeCard(const Model& model, const Primitive& card) {
    const auto image = analyze(model,card,false);
    return image ? splitUpright(card,*image) : std::nullopt;
}

TreeCardRanges prepareTreeCard(const Model& model, Primitive& mesh, bool pine) {
    const TreeCardRange original{0,static_cast<std::uint32_t>(mesh.indices.size())};
    TreeCardRanges ranges{original,original,original,original};
    const auto card = analyze(model,mesh,true);
    if (!card) return ranges;
    int rows = card->height;
    if (card->upright) {
        auto split = splitUpright(mesh,*card);
        if (!split) return ranges;
        rows = int(std::lround(split->canopyV * card->height));
        ranges.canopyY = {card->origin.position.y + card->dv.y*split->canopyV, card->origin.position.y};
        mesh = std::move(split->mesh);
        ranges.split = {original.count,static_cast<std::uint32_t>(mesh.indices.size())-original.count};
    }

    const auto [rectangle,polygon] = fitCard(*card,rows,pine);
    if (rectangle.empty()) {
        ranges.outline = ranges.rectangle = ranges.split;
        return ranges;
    }
    ranges.rectangle = appendFit(mesh,*card,rectangle,ranges.split);
    ranges.outline = polygon == rectangle ? ranges.rectangle : appendFit(mesh,*card,polygon,ranges.split);
    return ranges;
}

TreeCardRanges prepareShrubCards(const Model& model, Primitive& mesh) {
    const TreeCardRange original{0,static_cast<std::uint32_t>(mesh.indices.size())};
    TreeCardRanges ranges{original,original,original,original};
    if (mesh.vertices.size()!=12 || mesh.indices.size()!=18 || model.images.size()!=1) return ranges;
    const auto& atlas = model.images.front();
    if (atlas.width<=0 || atlas.height<=0 ||
        atlas.rgba.size()!=std::size_t(atlas.width)*atlas.height*4) return ranges;

    // forestShrubModel already crops each atlas region to its alpha bounds.
    // Work in local [0,1] UVs and map back into the original atlas at upload.
    const glm::vec2 pixels(atlas.width,atlas.height);
    Primitive fitted = mesh;
    for (std::size_t i=0; i<12; i+=4) {
        const auto& a = mesh.vertices[i];
        const auto& c = mesh.vertices[i+2];
        const glm::ivec2 start(glm::round(a.uv*pixels)), end(glm::round(c.uv*pixels));
        const auto size = end-start;
        if (start.x<0 || start.y<0 || end.x>atlas.width || end.y>atlas.height ||
            size.x<32 || size.y<32) return ranges;
        Card card{a,mesh.vertices[i+3].position-a.position,mesh.vertices[i+1].position-a.position,
                  false,false,size.x,size.y,-1,{},{},c.uv-a.uv};
        scanMask(card,atlas,start,16);
        const auto fit = fitCard(card,size.y,false);
        if (fit.outline.empty()) return ranges;
        card.append(fitted,fit.outline);
    }
    ranges.outline = {original.count,static_cast<std::uint32_t>(fitted.indices.size())-original.count};
    mesh = std::move(fitted);
    return ranges;
}
} // namespace viewer
