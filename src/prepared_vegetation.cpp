#include "prepared_vegetation.hpp"
#include "file_fingerprint.hpp"
#include "forest_shrub.hpp"
#include "model_io.hpp"
#include "tree_color.hpp"

#include <json.hpp>
#include <stb_image.h>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace viewer {
namespace fs = std::filesystem;
ImageData loadVegetationTexture(const std::filesystem::path& path) {
    ImageData result; int channels=0;
    if (!stbi_info(path.u8string().c_str(),&result.width,&result.height,&channels) ||
        result.width<1||result.height<1||result.width>4096||result.height>4096)
        throw std::runtime_error("Invalid vegetation texture: "+path.string());
    std::unique_ptr<unsigned char,decltype(&stbi_image_free)> pixels(
        stbi_load(path.u8string().c_str(),&result.width,&result.height,&channels,4),stbi_image_free);
    if (!pixels) throw std::runtime_error("Cannot decode vegetation texture: "+path.string());
    result.rgba.assign(pixels.get(),pixels.get()+static_cast<std::size_t>(result.width)*result.height*4);
    return result;
}

void prepareVegetationGeometry(const TreeAsset& asset, PreparedVegetation& result) {
    const auto& source = asset.model;
    result.geometry = source.primitives;
    const bool fit = asset.matchCanopyColor && treeBillboardLayout(source);
    const bool shrub = source.draws.size()==1 && source.draws.front().name=="forest_shrub";
    for (auto& primitive : result.geometry) {
        if (fit) result.cards.push_back(prepareTreeCard(source, primitive, asset.id=="pine"));
        else if (shrub) result.cards.push_back(prepareShrubCards(source, primitive));
        else {
            const TreeCardRange full{0,static_cast<std::uint32_t>(primitive.indices.size())};
            result.cards.push_back({full,full,full,full});
        }
    }
}

namespace {
using Json = nlohmann::json;
constexpr unsigned version = 1;
std::string kind(const TreeAsset& asset) {
    if (asset.id=="forest_volume" || asset.id=="forest_shrub" || asset.id=="pine") return asset.id;
    return asset.matchCanopyColor ? "tree" : "dry";
}
Json encode(const Primitive& mesh, const TreeCardRanges& cards) {
    Json vertices = Json::array(), ranges = Json::array();
    for (const auto& v : mesh.vertices)
        vertices.push_back({v.position.x,v.position.y,v.position.z,v.normal.x,v.normal.y,v.normal.z,
                            v.uv.x,v.uv.y,v.color.r,v.color.g,v.color.b,v.color.a});
    for (auto range : {cards.original,cards.split,cards.rectangle,cards.outline})
        ranges.push_back({range.first,range.count});
    return {{"vertices",vertices},{"indices",mesh.indices},{"material",mesh.material},
            {"ranges",ranges},{"canopy",{cards.canopyY.x,cards.canopyY.y}}};
}
void require(bool ok) {
    if (!ok) throw std::runtime_error("Invalid or outdated vegetation data");
}
float finite(const Json& value) {
    const auto number = value.get<float>();
    require(std::isfinite(number));
    return number;
}
void decode(const Json& doc, PreparedVegetation& data) {
    auto& p = data.geometry.emplace_back();
    p.material = doc.at("material").get<int>();
    for (const auto& v : doc.at("vertices")) {
        require(v.is_array() && v.size()==12);
        p.vertices.push_back({{finite(v[0]),finite(v[1]),finite(v[2])},
                              {finite(v[3]),finite(v[4]),finite(v[5])},{finite(v[6]),finite(v[7])},
                              {finite(v[8]),finite(v[9]),finite(v[10]),finite(v[11])}});
    }
    p.indices = doc.at("indices").get<std::vector<std::uint32_t>>();
    for (auto index:p.indices) require(index<p.vertices.size());
    const auto range = [&](int i) {
        const auto& r = doc.at("ranges").at(i);
        const auto first=r.at(0).get<std::uint32_t>(), count=r.at(1).get<std::uint32_t>();
        require(count%3==0 && std::uint64_t(first)+count<=p.indices.size());
        return TreeCardRange{first,count};
    };
    const auto& canopy=doc.at("canopy");
    data.cards.push_back({range(0),range(1),range(2),range(3),{finite(canopy.at(0)),finite(canopy.at(1))}});
}
Model volume(ImageData image) {
    Model model;
    model.images.push_back(std::move(image));
    model.textures.push_back({0});
    Material m; m.baseColorTexture=0; m.unlit=true;
    model.materials.push_back(m);
    return model;
}
void loadPrepared(TreeAsset& asset, const fs::path& directory) {
    const auto file = directory/"manifest.json";
    require(fs::file_size(file)<=4*1024*1024);
    std::ifstream input(file);
    const auto doc = Json::parse(input);
    require(doc.at("version")==version && doc.at("kind")==kind(asset) &&
            doc.at("source")==fileSha256(asset.path));
    auto data = std::make_shared<PreparedVegetation>();
    for (const auto& item : doc.at("images")) {
        auto path = directory/(std::to_string(data->images.size())+".ktx2");
        const int w=item.at("width").get<int>(), h=item.at("height").get<int>();
        require(w>0 && w<=4096 && h>0 && h<=4096 && fs::is_regular_file(path));
        data->images.push_back({asset.path,path,item.at("sha256").get<std::string>(),w,h});
    }
    for (const auto& rgb : doc.at("means")) {
        if (rgb.is_null()) data->means.emplace_back();
        else data->means.emplace_back(glm::vec3(finite(rgb.at(0)),finite(rgb.at(1)),finite(rgb.at(2))));
    }
    for (const auto& primitive : doc.at("geometry")) decode(primitive,*data);
    const auto& first = data->images.at(0);
    ImageData dimensions{first.width, first.height, {}};
    Model model;
    if (asset.id=="forest_volume") model=volume(std::move(dimensions));
    else if (asset.id=="forest_shrub") {
        // prepareShrubCards keeps the original three quads first.
        auto original=data->geometry.at(0);
        require(original.vertices.size()>=12 && data->cards.at(0).original.count==18);
        original.vertices.resize(12);
        original.indices.resize(18);
        for (auto i:original.indices) require(i<12);
        model=forestShrubModel(std::move(dimensions),std::move(original));
    } else model=loadModelGeometry(asset.path);
    require(data->images.size()==model.images.size() && data->geometry.size()==model.primitives.size() &&
            data->means.size()==model.materials.size());
    for (std::size_t i=0;i<model.images.size();++i)
        require(data->images[i].width==model.images[i].width && data->images[i].height==model.images[i].height);
    for (std::size_t i=0;i<model.primitives.size();++i) {
        const auto& p=model.primitives[i];
        require(data->geometry[i].material==p.material && data->cards[i].original.first==0 &&
                data->cards[i].original.count==p.indices.size());
    }
    asset.model=std::move(model);
    asset.prepared=std::move(data);
}
} // namespace

TreeAsset loadVegetationAsset(const std::string& id, const fs::path& path, bool usePrepared, bool matchCanopy) {
    TreeAsset asset{id,path,{},matchCanopy};
    auto directory=path;
    directory+=".vegetation";
    if (usePrepared && fs::is_regular_file(directory/"manifest.json")) {
        try {
            loadPrepared(asset,directory);
            return asset;
        } catch (const std::exception& e) {
            std::cerr<<"Using original vegetation "<<path<<" ("<<e.what()<<")\n";
        }
    }
    if (id=="forest_volume") asset.model=volume(loadVegetationTexture(path));
    else if (id=="forest_shrub") asset.model=forestShrubModel(loadVegetationTexture(path));
    else asset.model=loadModel(path);
    return asset;
}

void writeVegetationMetadata(const TreeAsset& asset, const fs::path& directory, const std::string& sourceDigest) {
    Json images=Json::array(), colors=Json::array(), meshes=Json::array();
    for (const auto& image : asset.model.images) {
        const auto file=directory/(std::to_string(images.size())+".ktx2");
        images.push_back({{"width",image.width},{"height",image.height},{"sha256",fileSha256(file)}});
    }
    for (const auto& m : asset.model.materials) {
        auto mean=visibleTextureColor(asset.model,m);
        colors.push_back(mean ? Json::array({mean->x,mean->y,mean->z}) : Json(nullptr));
    }
    PreparedVegetation data;
    prepareVegetationGeometry(asset,data);
    for (std::size_t i=0;i<data.geometry.size();++i) meshes.push_back(encode(data.geometry[i],data.cards[i]));
    const Json doc={{"version",version},{"kind",kind(asset)},{"source",sourceDigest},
                    {"images",images},{"means",colors},{"geometry",meshes}};
    std::ofstream out(directory/"manifest.json",std::ios::binary);
    out<<doc.dump()<<'\n';
    out.close();
    if (!out) throw std::runtime_error("Failed to write vegetation manifest");
    TreeAsset check{asset.id,asset.path,{},asset.matchCanopyColor};
    loadPrepared(check,directory);
}
} // namespace viewer
