#include "forest_layer.hpp"
#include "crop_layer.hpp"
#include "crop_cover.hpp"
#include "forest_placement.hpp"
#include "forest_shrub.hpp"
#include "prepared_vegetation.hpp"
#include "vegetation_palette.hpp"
#include "tree_card_split.hpp"
#include "vegetation_blast.hpp"
#include "collision_world.hpp"
#include "file_fingerprint.hpp"
#include <json.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

namespace {
using Json = nlohmann::json;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
viewer::ForestPolygon shape() {
    return {{{0,0},{60,0},{60,20},{20,20},{20,60},{0,60},{0,0}},
            {{{4,4},{4,12},{12,12},{12,4},{4,4}}}};
}
void checkGeometry() {
    const auto polygon = shape();
    viewer::validateForestPolygon(polygon);
    require(std::abs(viewer::forestArea(polygon)-1936)<1e-8, "Wrong polygon area");
    require(!viewer::forestContains(polygon,{8,8}), "Hole classified as forest");
    require(!viewer::forestContains(polygon,{40,40}), "Concavity filled");
    const auto ground = [](glm::dvec2 p) { return std::optional<float>(p.x*.1+p.y*.2); };
    const auto meshes = viewer::forestVolume(polygon,ground,16,16);
    double area = 0;
    const auto& top = meshes.second;
    for (std::size_t i=0; i<top.indices.size(); i+=3) {
        const auto a=top.vertices[top.indices[i]].position;
        const auto b=top.vertices[top.indices[i+1]].position;
        const auto c=top.vertices[top.indices[i+2]].position;
        const auto normal=glm::cross(b-a,c-a);
        require(normal.y>=-1e-5f, "Canopy winding faces down");
        area+=normal.y*.5;
        if (normal.y>1e-6f) {
            const auto center=(a+b+c)/3.f;
            require(viewer::forestContains(polygon,{center.x,-center.z}), "Canopy triangle fills excluded area");
        }
    }
    require(std::abs(area-1936)<.01, "Canopy triangulation lost polygon area");
    for (const auto& vertex:top.vertices)
        require(std::abs(vertex.position.y-(*ground({vertex.position.x,-vertex.position.z})+16))<.001,
                "Canopy does not follow terrain in X east/Z south frame");
    bool repeats=false;
    for (const auto& vertex:meshes.first.vertices) if (vertex.uv.x>1) repeats=true;
    require(repeats, "Forest walls do not repeat their texture in metres");
    auto invalid=shape(); invalid.holes[0][1]={40,40};
    bool rejected=false;
    try {viewer::validateForestPolygon(invalid);} catch (const std::runtime_error&) {rejected=true;}
    require(rejected, "Malformed hole accepted");
}
void checkPlacement() {
    const auto polygon=shape();
    const auto first=viewer::forestTreeCandidates(polygon,"patch-A",123,5,12,20);
    (void)viewer::forestTreeCandidates(polygon,"unrelated",123,5,12,20);
    const auto second=viewer::forestTreeCandidates(polygon,"patch-A",123,5,12,20);
    const auto other=viewer::forestTreeCandidates(polygon,"patch-B",123,5,12,20);
    require(!first.empty() && first.size()==second.size(), "Placement is not repeatable");
    for (std::size_t i=0; i<first.size(); ++i) {
        require(first[i].eastNorth==second[i].eastNorth && first[i].height==second[i].height &&
                first[i].yaw==second[i].yaw, "Seeded placement changed between runs");
        require(viewer::forestContains(polygon,first[i].eastNorth), "Tree planted outside forest or in a hole");
        require(first[i].height>=12 && first[i].height<=20, "Tree height outside configured range");
    }
    require(first.front().eastNorth!=other.front().eastNorth, "Patch IDs do not influence placement");
    viewer::ForestPatch patch; patch.bounds={{-10,0,-10},{10,20,10}};
    require(viewer::forestUsesTrees(patch,{0,2,0},false,350), "Camera inside forest selected volume");
    require(!viewer::forestUsesTrees(patch,{1000,2,0},false,350), "Distant forest selected trees");
    require(viewer::forestUsesTrees(patch,{1000,2,0},true,350), "Scope failed to force individual trees");
    require(!viewer::forestUsesTrees(patch,{0,1000,0},false,350), "High aerial camera selected nearby trees");
}
void checkOldForest() {
    const viewer::ForestPolygon square{{{0,0},{500,0},{500,500},{0,500},{0,0}},
        {{{200,200},{200,300},{300,300},{300,200},{200,200}}}};
    const auto core=viewer::oldForestPolygon(square);
    require(core.exterior==std::vector<glm::dvec2>{{125,125},{375,125},{375,375},{125,375},{125,125}},
            "Old forest must halve distances about the vertex mean without double-counting closure");
    const auto base=viewer::forestTreeCandidates(square,"density",123,5,12,20);
    const auto old=viewer::oldForestTreeCandidates(square,core,"density",123,5,12,20);
    require(old.size()>base.size(), "Old forest did not add trees");
    std::size_t inner=0;
    for (std::size_t i=0;i<old.size();++i) {
        const auto& tree=old[i];
        require(viewer::forestContains(square,tree.eastNorth), "Old forest filled a clearing or left its footprint");
        if (i<base.size()) {
            require(tree.eastNorth==base[i].eastNorth && tree.yaw==base[i].yaw,
                    "Old forest moved the original tree lattice");
            const bool inside=viewer::forestContains(core,tree.eastNorth);
            require(tree.oldForest==inside && std::abs(tree.height-base[i].height*(inside?1.2f:1.f))<1e-5,
                    "Old forest size increase leaked outside the contracted ring");
            if (inside) ++inner;
        } else require(tree.oldForest && viewer::forestContains(core,tree.eastNorth), "Additional tree escaped old forest");
    }
    const double density=static_cast<double>(old.size()-base.size())/inner;
    require(density>.18 && density<.22, "Old forest is not 20% denser");
    // The vertex mean of this C shape is in its open notch. Contraction alone
    // can extend outside the original footprint and must be intersected with it.
    const viewer::ForestPolygon concave{{{0,0},{100,0},{100,20},{20,20},{20,80},{100,80},{100,100},{0,100},{0,0}}, {}};
    const auto contracted=viewer::oldForestPolygon(concave);
    for (const auto& tree:viewer::oldForestTreeCandidates(concave,contracted,"concave",5,3,10,10))
        require(viewer::forestContains(concave,tree.eastNorth), "Contraction planted trees in a concave notch");
    // A nonuniform boundary distinguishes the requested vertex mean from an area centroid.
    const viewer::ForestPolygon uneven{{{0,0},{20,0},{40,0},{40,40},{0,40},{0,0}}, {}};
    require(viewer::oldForestPolygon(uneven).exterior.front()==glm::dvec2(10,8),
            "Old forest center must average border vertices, not use the area centroid");
}
void checkShrubs() {
    std::size_t primary=0, clusters=0, dry=0, total=0;
    for (int i=0;i<10000;++i) {
        const auto id="tree-"+std::to_string(i);
        const auto shrubs=viewer::forestShrubCandidates({40,-30},id,123);
        const auto repeat=viewer::forestShrubCandidates({40,-30},id,123);
        require(shrubs.size()==repeat.size(), "Shrub counts are not deterministic");
        if (shrubs.empty()) continue;
        ++primary;
        if (shrubs.size()==3) ++clusters;
        require(shrubs.size()==1||shrubs.size()==3, "Shrub clusters recursed or have the wrong count");
        require(shrubs.front().eastNorth==glm::dvec2(40,-30), "Primary shrub is not at its tree");
        for (std::size_t j=0;j<shrubs.size();++j) {
            const auto& shrub=shrubs[j];
            require(shrub.eastNorth==repeat[j].eastNorth && shrub.height==repeat[j].height && shrub.yaw==repeat[j].yaw && shrub.dry==repeat[j].dry,
                    "Shrub placement changed between runs");
            require(glm::length(shrub.eastNorth-glm::dvec2(40,-30))<=5.00001, "Shrub neighbor is outside 5 m radius");
            require(shrub.height>=1.5f&&shrub.height<=3.5f&&shrub.yaw>=0&&shrub.yaw<6.283186f, "Shrub size or yaw is outside limits");
            if (j) require(shrub.yaw!=shrubs.front().yaw, "Shrub neighbors reused the primary rotation");
            ++total; if(shrub.dry) ++dry;
        }
    }
    require(primary>5700&&primary<6300, "Primary shrub chance is not 60%");
    const double chance=static_cast<double>(clusters)/primary;
    require(chance>.17&&chance<.23, "Shrub neighbor chance is not 20% conditional on a primary");
    require(dry>total*.22&&dry<total*.28,"Dry shrub subset is not approximately 25%");
    const auto shrub=viewer::forestShrubModel({2,2,std::vector<std::uint8_t>(16,255)});
    require(shrub.draws.size()==1&&shrub.primitives.size()==1, "Shrub must use a single shared mesh");
    const auto& mesh=shrub.primitives[0];
    require(mesh.vertices.size()==12&&mesh.indices.size()==18, "Shrub must have exactly three cards");
    for (std::size_t i=0;i<mesh.vertices.size();++i) {
        const auto p=mesh.vertices[i].position;
        if (i<4) require(p.z==0, "First shrub upright is not in XY");
        else if (i<8) require(p.x==0, "Second shrub upright is not perpendicular");
        else require(p.y==.25f, "Horizontal shrub card is not at 25% height");
    }
    require(shrub.boundsMax-shrub.boundsMin==glm::vec3(4,1,4), "Shrub height must be one quarter of its width");
    for (std::size_t i=0;i<mesh.vertices.size();i+=4) {
        const auto a=mesh.vertices[i+1].position-mesh.vertices[i].position;
        const auto b=mesh.vertices[i+2].position-mesh.vertices[i+1].position;
        require(glm::length(a)==(i<8?1.f:4.f)&&glm::length(b)==4&&glm::dot(a,b)==0,
                "Shrub upright cards must be 4:1 and the horizontal card square");
    }
    require(shrub.materials[0].unlit&&shrub.materials[0].doubleSided&&shrub.materials[0].alphaMode=="MASK",
            "Shrub lost unlit double-sided alpha masking");
    // A shifted divider must not leak a strip of the side view onto the top.
    viewer::ImageData atlas{16,2,std::vector<std::uint8_t>(128,0)};
    for (int y=0;y<2;++y) for (int x=1;x<15;++x)
        if (x!=9) atlas.rgba[(y*16+x)*4+3]=255;
    const auto shifted=viewer::forestShrubModel(atlas);
    require(shifted.primitives[0].vertices[8].uv.x==10.f/16,
            "Shrub atlas divider mixed side pixels into top view");
    auto small=shifted.primitives[0];
    require(viewer::prepareShrubCards(shifted,small).outline.first==0,
            "Tiny shrub atlas should keep the source mesh");

    // Both side cards use the same off-centre UV rectangle. The top has
    // different dimensions and a different offset in both directions.
    viewer::ImageData leaves{256,128,std::vector<std::uint8_t>(256*128*4)};
    for (int y=0;y<128;++y) for (int x=0;x<256;++x) {
        const auto side=(x-63)*(x-63)+(y-58)*(y-58);
        const auto top=(x-196)*(x-196)+(y-73)*(y-73);
        if (side<=52*52 || top<=45*45) leaves.rgba[4*(y*256+x)+3]=255;
    }
    const auto model=viewer::forestShrubModel(std::move(leaves));
    const auto& original=model.primitives.front();
    auto fitted=original;
    const auto ranges=viewer::prepareShrubCards(model,fitted);
    require(ranges.outline.first==18 && ranges.outline.count==54 &&
            std::equal(original.indices.begin(),original.indices.end(),fitted.indices.begin()),
            "Shrub fit must retain the original range and append three octagons");
    for (unsigned i=ranges.outline.first;i<fitted.indices.size();i+=3) {
        const auto& a=fitted.vertices.at(fitted.indices[i]);
        const auto& b=fitted.vertices.at(fitted.indices[i+1]);
        const auto& c=fitted.vertices.at(fitted.indices[i+2]);
        require(glm::dot(glm::cross(b.position-a.position,c.position-a.position),a.normal)>0,
                "Shrub outline flipped or collapsed a triangle");
        const int base=a.normal.z>0 ? 0 : a.normal.x>0 ? 4 : 8;
        const auto& first=original.vertices[base];
        const auto span=original.vertices[base+2].uv-first.uv;
        for (const auto* vertex : {&a,&b,&c}) {
            const auto uv=(vertex->uv-first.uv)/span;
            const auto p=first.position+uv.x*(original.vertices[base+3].position-first.position)
                                       +uv.y*(original.vertices[base+1].position-first.position);
            require(uv.x>=0 && uv.x<=1 && uv.y>=0 && uv.y<=1 &&
                    glm::length(p-vertex->position)<2e-6f,"Shrub outline escaped or stretched its atlas region");
        }
    }
}
void checkDryTrees() {
    const viewer::ForestPolygon polygon{{{0,0},{500,0},{500,500},{0,500},{0,0}},
        {{{200,200},{200,300},{300,300},{300,200},{200,200}}}};
    const auto core=viewer::oldForestPolygon(polygon);
    const auto usable=[](const viewer::ForestDryTreeCandidate& tree) {return tree.eastNorth.x>160;};
    const auto first=viewer::forestDryTreeCandidates(polygon,core,"dry-test",123,10000,usable);
    const auto repeat=viewer::forestDryTreeCandidates(polygon,core,"dry-test",123,10000,usable);
    require(first.size()==repeat.size(), "Dry tree count is not deterministic");
    std::size_t primaries=0,companions=0;
    for (std::size_t i=0;i<first.size();++i) {
        const auto& tree=first[i]; const auto& other=repeat[i];
        require(tree.eastNorth==other.eastNorth&&tree.height==other.height&&tree.yaw==other.yaw&&
                tree.primaryIndex==other.primaryIndex&&tree.companion==other.companion,
                "Dry trees changed between identical runs");
        require(viewer::forestContains(polygon,tree.eastNorth)&&viewer::forestContains(core,tree.eastNorth)&&usable(tree),
                "Dry tree escaped forest/hole/exclusion constraints");
        require(tree.height>=3.5f&&tree.height<=6&&tree.yaw>=0&&tree.yaw<6.283186f,
                "Dry tree height or rotation outside requested range");
        if (!tree.companion) {
            require(tree.primaryIndex==primaries++, "Dry tree primary indices are unstable");
        } else {
            ++companions;
            require(i>0&&!first[i-1].companion&&first[i-1].primaryIndex==tree.primaryIndex,
                    "Dry companions recursed or lack a primary");
            const auto& parent=first[i-1];
            const auto distance=glm::length(parent.eastNorth-tree.eastNorth);
            require(distance>=1.5&&distance<=5, "Companion is outside the nearby 1.5..5 m annulus");
            require(parent.yaw!=tree.yaw&&parent.height!=tree.height, "Companion reused its parent's size or rotation");
        }
    }
    require(primaries==900, "Dry primary count must be 9% of existing old trees");
    require(companions>60&&companions<120, "Dry companion chance is not 10%");
    for (const auto count:{0u,5u,6u,50u,100u}) {
        const auto trees=viewer::forestDryTreeCandidates(polygon,core,"rounding",123,count,usable);
        std::size_t primary=0;
        for (const auto& tree:trees) primary+=!tree.companion;
        const std::size_t expected=count==6?1:count==50?5:count==100?9:0;
        require(primary==expected, "Dry tree quota was not rounded to nearest integer");
    }
    const auto other=viewer::forestDryTreeCandidates(polygon,core,"other-patch",123,10000,usable);
    require(first.front().eastNorth!=other.front().eastNorth, "Dry trees ignore patch identity");
    bool rejected=false;
    try {
        (void)viewer::forestDryTreeCandidates(polygon,core,"blocked",123,100,
            [](const viewer::ForestDryTreeCandidate&) {return false;});
    } catch (const std::runtime_error&) {rejected=true;}
    require(rejected, "An impossible dry-tree quota must fail within bounded work");
}
void append32(std::vector<unsigned char>& bytes, std::uint32_t value) {
    for (int i=0;i<4;++i) bytes.push_back(static_cast<unsigned char>(value>>(i*8)));
}
struct Fixtures {
    std::filesystem::path directory=std::filesystem::current_path()/
        ("forest-fixtures-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::path map=directory/"map.glb", config=directory/"forests.json";
    Fixtures() {
        std::filesystem::create_directories(directory);
        std::ofstream(map)<<"fingerprinted synthetic map";
        // A tiny solid-green PNG; the viewer intentionally supports PNG/JPEG.
        const unsigned char png[]={0x89,0x50,0x4e,0x47,0x0d,0x0a,0x1a,0x0a,0,0,0,0x0d,
            0x49,0x48,0x44,0x52,0,0,0,2,0,0,0,2,8,2,0,0,0,0xfd,0xd4,0x9a,0x73,
            0,0,0,0x16,0x49,0x44,0x41,0x54,0x78,0x9c,0x63,0x64,8,0x60,0x60,0x60,
            0x60,0x60,0x62,0x60,0x60,0x60,0x60,0x60,0,0,3,0xea,0,0x54,0x21,0xb8,
            0x51,0xca,0,0,0,0,0x49,0x45,0x4e,0x44,0xae,0x42,0x60,0x82};
        std::ofstream texture(directory/"tile.png",std::ios::binary);
        texture.write(reinterpret_cast<const char*>(png),sizeof(png));
        std::vector<unsigned char> binary;
        for (const auto p:{glm::vec3(-2,0,0),glm::vec3(2,0,0),glm::vec3(0,10,2)})
            for (int i=0;i<3;++i) {std::uint32_t bits; std::memcpy(&bits,&p[i],4); append32(binary,bits);}
        for (const auto i:{0u,1u,2u}) append32(binary,i);
        Json doc={
            {"asset",{{"version","2.0"}}},{"scene",0},
            {"scenes",Json::array({{{"nodes",{0}}}})},
            {"nodes",Json::array({{{"mesh",0}}})},
            {"meshes",Json::array({{{"primitives",Json::array({{{"attributes",{{"POSITION",0}}},{"indices",1},{"material",0}}})}}})},
            {"materials",Json::array({{{"alphaMode","MASK"},{"doubleSided",true},{"extensions",{{"KHR_materials_unlit",Json::object()}}}}})},
            {"extensionsUsed",{"KHR_materials_unlit"}},
            {"buffers",Json::array({{{"byteLength",binary.size()}}})},
            {"bufferViews",Json::array({{{"buffer",0},{"byteOffset",0},{"byteLength",36}},{{"buffer",0},{"byteOffset",36},{"byteLength",12}}})},
            {"accessors",Json::array({{{"bufferView",0},{"componentType",5126},{"count",3},{"type","VEC3"}},{{"bufferView",1},{"componentType",5125},{"count",3},{"type","SCALAR"}}})},
            {"extras",{{"units","meters"},{"upAxis","+Y"},{"origin","visible trunk base"},{"visibleHeightMeters",10}}}};
        auto text=doc.dump(); while (text.size()%4) text+=' ';
        std::vector<unsigned char> glb;
        append32(glb,0x46546c67); append32(glb,2); append32(glb,static_cast<std::uint32_t>(28+text.size()+binary.size()));
        append32(glb,static_cast<std::uint32_t>(text.size())); append32(glb,0x4e4f534a);
        glb.insert(glb.end(),text.begin(),text.end()); append32(glb,static_cast<std::uint32_t>(binary.size())); append32(glb,0x004e4942);
        glb.insert(glb.end(),binary.begin(),binary.end());
        std::ofstream tree(directory/"tree.glb",std::ios::binary);
        tree.write(reinterpret_cast<const char*>(glb.data()),glb.size());
        std::ofstream dry(directory/"dry_tree_impostor.glb",std::ios::binary);
        dry.write(reinterpret_cast<const char*>(glb.data()),glb.size());
    }
    ~Fixtures() {std::error_code error; std::filesystem::remove_all(directory,error);}
    Json document() const {
        return {{"schema","godollo.forest_patches"},{"version",1},
            {"source",{{"map_sha256",viewer::fileSha256(map)}}},
            {"coordinate_frame",{{"units","meters"},{"coordinate_order",{"east","north"}},{"crs","EPSG:32634"},{"origin_projected_m",{100000,200000}}}},
            {"runtime",{{"tree_asset","tree.glb"},{"side_texture","tile.png"},{"top_texture","tile.png"},{"shrub_texture","tile.png"},{"tree_spacing_m",5}}},
            {"patches",Json::array({{{"id","A"},{"polygon",{{0,0},{20,0},{20,20},{0,20},{0,0}}},{"holes",Json::array()}},
                                   {{"id","B"},{"polygon",{{30,30},{60,30},{60,60},{30,60},{30,30}}},{"holes",Json::array()}}})}};
    }
    void write(const Json& doc) const {std::ofstream(config)<<doc.dump();}
};
viewer::Model terrainScene() {
    viewer::Model model; model.geographicFrame=viewer::Model::GeographicFrame{"EPSG:32634",{100000,200000}};
    model.boundsMin={0,0,-60}; model.boundsMax={60,18,0};
    viewer::Primitive terrain;
    for (const auto p:{glm::vec2(0,0),glm::vec2(60,0),glm::vec2(60,60),glm::vec2(0,60)}) {
        viewer::Vertex v; v.position={p.x,p.y,.1f*p.x+.2f*p.y}; terrain.vertices.push_back(v);
    }
    terrain.indices={0,1,2,0,2,3}; model.primitives.push_back(terrain);
    glm::mat4 root(1); root[1]={0,0,-1,0}; root[2]={0,1,0,0};
    model.draws.push_back({0,root,"terrain"});
    return model;
}
void checkPlantPaint() {
    using namespace viewer;
    const ImageData leaves{3,2,{155,160,40,255, 104,146,34,170, 25,20,19,0,
                                64,89,19,255, 80,124,23,61, 255,0,0,0}};
    auto padding = leaves;
    padding.rgba[20] = 0;
    const auto crop = cropPaint(Crop::Reedbed,false);
    const auto atlas = paintedVegetation(leaves,crop);
    const auto other = paintedVegetation(padding,crop);
    require(atlas.width==3 && atlas.height==2 && atlas.rgba!=leaves.rgba,
            "Rendering must paint the source at its original size");
    for (std::size_t i=0;i<leaves.rgba.size();i+=4) {
        require(atlas.rgba[i+3]==leaves.rgba[i+3],"Paint changed a coverage value");
        if (leaves.rgba[i+3])
            require(std::equal(atlas.rgba.begin()+i,atlas.rgba.begin()+i+3,other.rgba.begin()+i),
                    "Transparent padding affected a visible leaf");
    }
    const auto wheat = paintedVegetation(leaves,cropPaint(Crop::Wheat,true));
    require(wheat.rgba[0]>wheat.rgba[1] && atlas.rgba[0]<atlas.rgba[1],
            "Straw and reeds should retain distinct hues");
    TreeAsset side{"crop_side","reedbed.png",{}};
    require(vegetationPaint(side).plant==crop.plant && !vegetationPaint(side).canopy,
            "Prepared and fallback reeds use different palettes");
    side.path="reedbed.glb";
    require(vegetationPaint(side).plant==Plant::Broadleaf,"A tree ID was interpreted as a crop role");
}

void checkPreparedCropTextures(const Fixtures& files, const viewer::Model& scene, const viewer::CropLayer& original) {
    const auto crops = files.directory/"crops", forests = files.directory/"forests";
    const auto prepare = [](const std::filesystem::path& source, const char* kind, const char* suffix=".vegetation") {
        auto directory = source;
        directory += suffix;
        std::filesystem::create_directory(directory);
        // The CPU loader validates metadata. Only GPU upload opens the KTX2.
        std::ofstream(directory/"0.ktx2") << "placeholder";
        const auto asset = viewer::loadVegetationAsset(kind,source,false);
        viewer::writeVegetationMetadata(asset,directory,viewer::fileSha256(source));
    };
    prepare(forests/"shrub.png","forest_shrub");
    prepare(forests/"top.png","forest_volume");
    prepare(forests/"top.png","scrub_top",".scrub.vegetation");
    prepare(crops/"hedge_top.png","crop_top");
    prepare(crops/"reedbed.png","crop_side");
    viewer::PreparedVegetation prepared;
    const auto layer = viewer::loadCropLayer(files.map,crops,scene,true,&prepared);
    const auto sight = viewer::makeCropCover(viewer::loadCropLayout(files.map,crops,scene));
    require(sight->blocksSight({12,5.4f,-16},{12,5.4f,-20}) &&
            !sight->blocksSight({12,6,-16},{12,6,-20}) &&
            !sight->blocksSight({21,6,-16},{21,6,-20}),
            "Prepared scrub must use source cards at terrain height and leave clearings open");
    const auto& model = layer.columns;
    require(prepared.images.size()==6 && model.images.size()==6, "Lost partially prepared crop images");
    const auto index = [&](viewer::Crop crop, int face) { return model.textures.at(2*std::size_t(crop)+face).image; };
    using Kind = viewer::VegetationTexture;
    for (auto entry : {std::pair{index(viewer::Crop::Scrub,0),Kind::ScrubTop},
                       std::pair{index(viewer::Crop::Scrub,1),Kind::Original},
                       std::pair{index(viewer::Crop::Hedge,0),Kind::CropTop},
                       std::pair{index(viewer::Crop::Reedbed,1),Kind::CropSide}}) {
        const auto& image = prepared.images.at(entry.first);
        require(!image.ktx.empty() && image.kind==entry.second && model.images.at(entry.first).rgba.empty(),
                "Prepared crop image was decoded or assigned to the wrong slot");
    }
    for (int i : {index(viewer::Crop::Hedge,1),index(viewer::Crop::Reedbed,0)})
        require(model.images.at(i).rgba==original.columns.images.at(i).rgba && !model.images.at(i).rgba.empty(),
                "Partial bake lost unprepared crop pixels");
    const auto shrub = 2*std::size_t(viewer::Crop::Scrub)+1;
    const auto& cards = model.primitives.at(shrub);
    const auto& raw = original.columns.primitives.at(shrub);
    require(cards.indices==raw.indices && cards.vertices.size()==raw.vertices.size(),"Prepared scrub changed the cards");
    for (std::size_t i=0; i<cards.vertices.size(); ++i)
        require(cards.vertices[i].uv==raw.vertices[i].uv,"Prepared scrub changed atlas coordinates");
    std::ofstream(forests/"top.png.scrub.vegetation/manifest.json") << "{}";
    const auto fallback = viewer::loadCropLayer(files.map,crops,scene,true,&prepared);
    const auto roof = index(viewer::Crop::Scrub,0);
    require(fallback.columns.images.at(roof).rgba==std::vector<std::uint8_t>{36,117,19,255} &&
            prepared.images.at(roof).ktx.empty(), "Invalid scrub metadata lost the warm half-size roof");
}
void checkCropColumns() {
    const Fixtures files;
    const auto scene = terrainScene();
    for (auto crop : {"maize","sunflower","wheat"})
        for (auto suffix : {".png","_top.png"})
            std::filesystem::copy_file(files.directory/"tile.png",files.directory/(std::string(crop)+suffix));
    std::filesystem::create_directory(files.directory/"osm");
    const auto path = files.directory/"osm/crops.json";
    Json doc = {{"schema","godollo.crop-fields"},{"version",1},{"map_sha256",viewer::fileSha256(files.map)},
                {"crs","EPSG:32634"},{"origin_projected_m",{100000,200000}},{"cell_m",8},
                {"fields",Json::array({{{"crop","maize"},{"row_radians",0},{"cells",{{1,1},{2,1}}}}})}};
    std::ofstream(path)<<doc.dump();
    const auto layer = viewer::loadCropLayer(files.map,files.directory,scene);
    for (const auto& image : layer.columns.images)
        require(image.width==1 && image.height==1 && image.rgba.size()==4 &&
                image.rgba[1]==80 && image.rgba[3]==255,"Crop mip lost colour or coverage");
    const auto& roof = layer.columns.primitives.at(0);
    const auto& sides = layer.columns.primitives.at(1);
    require(roof.indices.size()==12 && sides.indices.size()==36,
            "Adjacent square crop columns must retain six outside walls and no common wall");
    for (const auto& v : roof.vertices) {
        const auto p = v.position;
        require(std::abs(p.y-(p.x*.1f-p.z*.2f)-viewer::cropCanopy(viewer::Crop::Maize))<.001f,
                "Crop canopy lost the terrain transform");
    }
    for (auto key : {"map_sha256","origin_projected_m"}) {
        auto stale = doc;
        if (key==std::string("map_sha256")) stale[key] = std::string(64,'0');
        else stale[key][0] = 100001;
        std::ofstream(path)<<stale.dump();
        bool rejected = false;
        try { (void)viewer::loadCropLayer(files.map,files.directory,scene); }
        catch (const std::runtime_error&) { rejected = true; }
        require(rejected,"Stale crop placement accepted");
    }

    // Cover-only layers must not require unused farm textures. The side
    // and canopy material slots stay fixed even when loaded out of order.
    const auto assets = files.directory/"crops";
    std::filesystem::create_directory(assets);
    std::filesystem::create_directory(files.directory/"forests");
    std::filesystem::copy_file(files.directory/"tile.png",files.directory/"forests/shrub.png");
    for (auto name : {"hedge","reedbed"})
        for (auto suffix : {".png","_top.png"})
            std::filesystem::copy_file(files.directory/"tile.png",assets/(std::string(name)+suffix));
    doc["version"] = 2;
    doc["fields"] = Json::array({
        {{"crop","scrub"},{"shrubs",{{12,18,.8,1.3,1.5}}}},
        {{"crop","hedge"},{"row_radians",0},{"cells",{{2,1},{3,1}}}},
        {{"crop","reedbed"},{"row_radians",1},{"cells",{{4,1}}}}});
    std::ofstream(path)<<doc.dump();
    const auto cover = viewer::loadCropLayer(files.map,assets,scene);
    const auto& plants = cover.columns;
    require(cover.blocks.size()==3 && plants.images.size()==5,"Unexpected plant batches or textures");
    const auto& bush = plants.primitives.at(2*std::size_t(viewer::Crop::Scrub)+1);
    require(bush.vertices.size()==12 && bush.indices.size()==18 && cover.blocks[0].volume[1].count==18,
            "Scrub must use the three forest cards in one cutout batch");
    const auto& bounds = cover.blocks[0].bounds;
    require(std::abs(bounds.minimum.y-4.72f)<.001f && std::abs(bounds.maximum.y-6.02f)<.001f &&
            std::abs(bounds.minimum.z+bounds.maximum.z+36.f)<.001f,"Scrub placement missed the slope or flipped north");
    require(cover.blocks[1].volume[1].count==36,"Hedge retained internal tile walls");
    const auto sight = viewer::makeCropCover(viewer::loadCropLayout(files.map,assets,scene));
    require(sight->blocksSight({10,5.9f,-17},{14,5.9f,-17}) &&
            !sight->blocksSight({10,6.1f,-17},{14,6.1f,-17}),
            "Rotated scrub sight missed the slope or used uniform scaling");
    require(!sight->blocksSight({23,6.35f,-12},{25,6.55f,-12}),
            "A grid seam must not add an upright hedge fringe");
    require(cover.blocks[2].volume[0].count==6,"Reedbed lost its opaque canopy");
    const auto& scrub = cover.blocks.front();
    require(viewer::selectScrub(scrub,{12,6,-18},true).cards.count==18,"Lost nearby shrub cards");
    for (int axis=0; axis<3; ++axis) {
        glm::vec3 eye(0);
        eye[axis] = 200;
        const auto range = viewer::selectScrub(scrub,eye,true).cards;
        require(range.count==6 && std::abs(bush.vertices.at(bush.indices.at(range.first)).normal[axis])>.7f,
                "Distant scrub did not retain the best-facing card");
    }
    // Two groups and a solitary shrub share the same visibility block.
    // The empty strip between the two groups must remain open.
    auto clustered = doc;
    clustered["fields"][0]["shrubs"] = {
        {10,18,.8,1,0},{12,18,.8,1,0},{14,18,.8,1,0},
        {28,18,.8,1,0},{30,18,.8,1,0},{32,18,.8,1,0},{45,18,.8,1,0}};
    std::ofstream(path)<<clustered.dump();
    std::filesystem::copy_file(files.directory/"tile.png",files.directory/"forests/top.png");
    const auto trial = viewer::loadCropLayer(files.map,assets,scene,true);
    checkPreparedCropTextures(files,scene,trial);
    const auto& group = trial.blocks.front();
    const auto& volume = trial.columns.primitives.at(2*std::size_t(viewer::Crop::Scrub));
    const auto& cards = trial.columns.primitives.at(2*std::size_t(viewer::Crop::Scrub)+1);
    require(group.clumps==2 && !volume.indices.empty(),"Failed to separate overlapping shrub groups");
    require(trial.scrubAnchors[0].size()==volume.vertices.size() &&
            trial.scrubAnchors[1].size()==cards.vertices.size(),
            "Each scrub vertex needs a blast anchor in both levels of detail");
    const auto close = viewer::selectScrub(group,{12,6,-18},true);
    require(close.cards.count==7*18 && close.clumps.count==0,"Clumping changed nearby shrubs");
    for (int axis=0; axis<3; ++axis) {
        glm::vec3 eye(0);
        eye[axis] = 200;
        const auto control = viewer::selectScrub(group,eye,false);
        const auto far = viewer::selectScrub(group,eye,true);
        require(control.cards.count==7*6 && !control.clumps.count,"Scrub control lost individual bushes");
        require(far.clumps.count==volume.indices.size() && far.cards.count==6,"Missing or duplicate distant scrub");
        const auto& single = cards.vertices.at(cards.indices.at(far.cards.first));
        require(single.position.x>42 && std::abs(single.normal[axis])>.7f,
                "Isolated shrub lost its original facing card");
    }
    for (std::size_t i=0; i<volume.indices.size(); i+=3) {
        const auto a = volume.vertices.at(volume.indices[i]).position;
        const auto b = volume.vertices.at(volume.indices[i+1]).position;
        const auto c = volume.vertices.at(volume.indices[i+2]).position;
        const auto& anchors = trial.scrubAnchors[0];
        require(anchors[volume.indices[i]].w==0 && anchors[volume.indices[i+1]].w==0 &&
                anchors[volume.indices[i+2]].w==1,"Only the crown of the one-metre clump should bend");
        require(glm::cross(b-a,c-a).y>0,"Clump would be culled from above");
        const float left = std::min({a.x,b.x,c.x}), right = std::max({a.x,b.x,c.x});
        require((left>=8 && right<=16) || (left>=26 && right<=34),"Clump filled a clearing");
        for (auto v : {a,b,c}) {
            const auto height = v.y-(.1f*v.x-.2f*v.z);
            require(height>-.2f && height<=1.01f,"Clump missed the terrain slope");
            require(glm::all(glm::greaterThanEqual(v,group.bounds.minimum)) &&
                    glm::all(glm::lessThanEqual(v,group.bounds.maximum)),"Clump escaped block culling bounds");
        }
    }
    // The small eastern neighbour overlaps but sits between two spokes
    // outside the outline. None of the three bushes may disappear.
    clustered["fields"][0]["shrubs"] = {
        {10,18,.8,1,0},{12,18,1,1,0},{14.402,18.995,.53,1,0}};
    std::ofstream(path)<<clustered.dump();
    const auto missed = viewer::loadCropLayer(files.map,assets,scene,true);
    const auto loose = viewer::selectScrub(missed.blocks.front(),{12,6,150},true);
    require(loose.clumps.count==0 && loose.cards.count==18,"Clump dropped an outlying shrub");
    doc["water_sha256"] = "missing";
    std::ofstream(path)<<doc.dump();
    bool staleWater = false;
    try { (void)viewer::loadCropLayer(files.map,assets,scene); }
    catch (const std::runtime_error&) { staleWater = true; }
    require(staleWater,"Stale water clearance mask accepted");
    doc.erase("water_sha256");
    doc["fields"][0]["shrubs"][0][2] = -1;
    std::ofstream(path)<<doc.dump();
    bool invalid = false;
    try { (void)viewer::loadCropLayer(files.map,assets,scene); }
    catch (const std::runtime_error&) { invalid = true; }
    require(invalid,"Negative shrub size accepted");
}
void checkPreparedShrubCover() {
    const Fixtures files;
    const auto source = files.directory / "tile.png";
    const auto directory = files.directory / "tile.png.vegetation";
    std::filesystem::create_directory(directory);
    // The visibility index must use the solid source mask even if the
    // rendering payload is unavailable or corrupt.
    std::ofstream(directory / "0.ktx2") << "invalid GPU data";
    const auto raw = viewer::loadVegetationAsset("forest_shrub", source, false);
    viewer::writeVegetationMetadata(raw, directory, viewer::fileSha256(source));
    viewer::TreeLayer trees;
    auto& asset = trees.assets.emplace_back(viewer::loadVegetationAsset("forest_shrub", source, true));
    require(asset.prepared && asset.model.images.at(0).rgba.empty(), "Expected a prepared shrub");
    trees.instances.emplace_back().undergrowth = viewer::UndergrowthKind::leafy;
    viewer::CollisionWorld world(viewer::Model{});
    viewer::setForestShrubCover(world, trees);
    require(!world.perceptionLineOfSight({.1f,.5f,-3}, {.1f,.5f,3}),
            "Prepared shrubs must preserve sight cover");
    require(asset.model.images.at(0).rgba.capacity()==0, "Kept temporary shrub pixels after indexing");
    std::ofstream(directory / "manifest.json") << "{}";
    const auto fallback = viewer::loadVegetationAsset("forest_shrub", source, true);
    require(!fallback.prepared && fallback.model.images.at(0).rgba == raw.model.images.at(0).rgba,
            "Invalid vegetation metadata must load the original image");
}
void checkShrubConfigurationCompatibility() {
    const Fixtures files;
    const auto scene=terrainScene(); const viewer::CollisionWorld world(scene);
    viewer::TreeLayer baseline;
    files.write(files.document());
    (void)viewer::loadForestLayer(files.config,files.map,scene,world,baseline);
    const auto check=[&](const Json& document,const char* expectedAtlas) {
        files.write(document);
        viewer::TreeLayer trees;
        (void)viewer::loadForestLayer(files.config,files.map,scene,world,trees);
        require(trees.assets[1].path.filename()==expectedAtlas,"Shrub atlas compatibility chose the wrong file");
        require(trees.instances.size()==baseline.instances.size(),"Shrub configuration changed placement counts");
        for (std::size_t i=0;i<trees.instances.size();++i)
            require(trees.instances[i].id==baseline.instances[i].id &&
                    trees.instances[i].transform==baseline.instances[i].transform &&
                    trees.instances[i].undergrowth==baseline.instances[i].undergrowth,
                    "Shrub configuration compatibility changed deterministic placement");
    };
    auto document=files.document();
    document["runtime"].erase("shrub_texture");
    document["runtime"]["bush_texture"]="tile.png";
    check(document,"tile.png");
    document["runtime"]["shrub_texture"]="tile.png";
    document["runtime"]["bush_texture"]="missing.png";
    check(document,"tile.png");
    std::filesystem::copy_file(files.directory/"tile.png",files.directory/"shrub.png");
    document["runtime"].erase("shrub_texture"); document["runtime"].erase("bush_texture");
    check(document,"shrub.png");
    document["runtime"]["bush_texture"]="bush.png";
    check(document,"shrub.png");
    document["runtime"].erase("bush_texture");
    std::filesystem::rename(files.directory/"shrub.png",files.directory/"bush.png");
    check(document,"bush.png");
    document["runtime"]["shrub_texture"]="shrub.png";
    check(document,"bush.png");
}
void checkLoader() {
    const Fixtures files; auto doc=files.document(); files.write(doc);
    const auto scene=terrainScene(); const viewer::CollisionWorld world(scene);
    viewer::TreeLayer trees;
    const auto layer=viewer::loadForestLayer(files.config,files.map,scene,world,trees);
    require(layer.patches.size()==2 && trees.assets.size()==3 && !trees.instances.empty(), "Runtime layer is empty");
    require(layer.volumePaint.plant==viewer::Plant::Forest && layer.volumePaint.canopy,
            "Uncompressed forest volumes lost the atlas palette");
    std::size_t shrubCount=0;
    for (const auto& tree:trees.instances) {
        const auto feet=glm::vec3(tree.transform[3]);
        require(feet.z<0 && std::abs(feet.y-(feet.x*.1f-feet.z*.2f))<.002f, "Tree frame or terrain elevation is wrong");
        if (!tree.collidable) {
            ++shrubCount;
            require(tree.blastResponsive, "Generated shrub is missing explosion response");
            require(tree.undergrowth!=viewer::UndergrowthKind::none,"Generated shrub is missing contact metadata");
            require(tree.asset==1&&tree.dimensions.x==4*tree.dimensions.y&&tree.dimensions.z==tree.dimensions.x&&
                    tree.dimensions.x>=6.f&&tree.dimensions.x<=14.f, "Shrub uses wrong asset, size or quarter-height proportions");
            bool inCore=false;
            for (const auto& patch:layer.patches)
                inCore=inCore||viewer::forestContains(patch.oldForest,{feet.x,-feet.z});
            require(inCore, "Shrub escaped old forest");
        } else require(!tree.blastResponsive, "Trunk trees unexpectedly acquired shrub deformation");
    }
    require(shrubCount>0, "Loader did not spawn any non-colliding shrubs");
    viewer::CollisionWorld withTrunks(scene);
    viewer::installTreeTrunks(withTrunks, trees);
    require(withTrunks.stats().trunks == trees.instances.size() - shrubCount &&
            withTrunks.stats().triangles == world.stats().triangles,
            "The gameplay trunk index must exclude shrubs and preserve the placement surface");
    for (const auto& patch:layer.patches)
        for (auto i=patch.firstTree;i<patch.firstTree+patch.treeCount;++i) {
            const auto bounds=viewer::vegetationBlastBounds(trees.instances[i]);
            require(glm::all(glm::greaterThanEqual(bounds.minimum,patch.bounds.minimum))&&
                    glm::all(glm::lessThanEqual(bounds.maximum,patch.bounds.maximum)),
                    "Patch bounds omit a generated shrub's blast motion");
        }
    std::size_t dryCount=0;
    for (const auto& patch:layer.patches) {
        std::size_t healthy=0,primary=0;
        for (std::size_t i=patch.firstTree;i<patch.firstTree+patch.treeCount;++i) {
            const auto& tree=trees.instances[i];
            const glm::dvec2 p(tree.transform[3].x,-tree.transform[3].z);
            if (tree.id.rfind("dry:",0)==0) {
                ++dryCount;
                if (tree.id.find(":companion")==std::string::npos) ++primary;
                require(tree.asset==2&&!trees.assets[tree.asset].matchCanopyColor,
                        "Dry tree uses the wrong asset or receives a green canopy tint");
                require(tree.dimensions.y>=3.5f&&tree.dimensions.y<=6&&viewer::forestContains(patch.oldForest,p),
                        "Dry tree received old-growth enlargement or escaped the old core");
            } else if (tree.collidable&&viewer::forestContains(patch.oldForest,p)) ++healthy;
        }
        require(primary==(healthy*9+50)/100, "Loaded dry-tree count includes shrubs or dry trees in its denominator");
    }
    require(dryCount>0, "Loader did not add the dry-tree population");
    std::map<std::string,glm::mat4> positions;
    for (const auto& tree:trees.instances) positions[tree.id]=tree.transform;
    std::swap(doc["patches"][0],doc["patches"][1]); files.write(doc);
    viewer::TreeLayer reordered;
    (void)viewer::loadForestLayer(files.config,files.map,scene,world,reordered);
    require(reordered.instances.size()==trees.instances.size(), "Reordering patches changed tree count");
    for (const auto& tree:reordered.instances) require(positions.at(tree.id)==tree.transform, "Reordering changed forest placements");
    doc["source"]["map_sha256"]=std::string(64,'0'); files.write(doc);
    bool rejected=false;
    try {(void)viewer::loadForestLayer(files.config,files.map,scene,world,trees);} catch (const std::runtime_error&) {rejected=true;}
    require(rejected && trees.instances.size()==positions.size() && trees.assets.size()==3, "Stale config accepted or mutated trees");
    doc=files.document(); doc["patches"][1]["id"]="A"; files.write(doc);
    rejected=false;
    try {(void)viewer::loadForestLayer(files.config,files.map,scene,world,trees);} catch (const std::runtime_error&) {rejected=true;}
    require(rejected && trees.instances.size()==positions.size(), "Failed partial load appended trees");
    doc=files.document(); doc["coordinate_frame"]["origin_projected_m"][0]=100100; files.write(doc);
    rejected=false;
    try {(void)viewer::loadForestLayer(files.config,files.map,scene,world,trees);} catch (const std::runtime_error&) {rejected=true;}
    require(rejected && trees.instances.size()==positions.size(), "Wrong coordinate frame accepted");
    doc=files.document(); files.write(doc);
    viewer::TreeLayer withDetected;
    withDetected.assets=trees.assets;
    withDetected.instances.push_back(trees.instances.front());
    const auto withDetection=viewer::loadForestLayer(files.config,files.map,scene,world,withDetected);
    require(withDetected.assets.size()==3, "Shared vegetation asset uploaded twice");
    require(withDetection.patches.front().detectedTrees==std::vector<std::size_t>{0}, "Detected tree not associated with its forest LoD");
    const auto existing=glm::vec3(withDetected.instances.front().transform[3]);
    for (std::size_t i=1;i<withDetected.instances.size();++i)
        if (withDetected.instances[i].collidable) require(glm::length(glm::vec2(withDetected.instances[i].transform[3].x-existing.x,
            withDetected.instances[i].transform[3].z-existing.z))>=3, "Tree generated too close to detector placement");
}
void checkDetectedOldTrees() {
    const Fixtures files; auto doc=files.document();
    const auto scene=terrainScene(); const viewer::CollisionWorld world(scene);
    viewer::TreeLayer trees;
    // An authoritative reflected/sheared matrix must retain its axes and feet.
    viewer::TreeInstance inner; inner.id="detected-inner"; inner.dimensions={4,10,4};
    inner.transform[0]={-1,0,0,0}; inner.transform[2]={.3f,0,1,0};
    inner.transform[3]={10,3,-10,1}; inner.boundsMin={6,3,-14}; inner.boundsMax={14,13,-6};
    auto outer=inner; outer.id="detected-outer"; outer.transform[3]={2,.6f,-2,1};
    outer.boundsMin={-2,.6f,-6}; outer.boundsMax={6,10.6f,2};
    trees.assets.push_back({"tree",files.directory/"tree.glb",viewer::loadModel(files.directory/"tree.glb")});
    trees.instances={inner,outer};
    doc["patches"][1]["id"]="A"; files.write(doc);
    bool rejected=false;
    try {(void)viewer::loadForestLayer(files.config,files.map,scene,world,trees);} catch (const std::runtime_error&) {rejected=true;}
    require(rejected&&trees.instances.size()==2&&trees.assets.size()==1&&trees.instances[0].transform==inner.transform,
            "Failed load partially enlarged detected trees or published shrubs");
    doc=files.document(); files.write(doc);
    const auto forest=viewer::loadForestLayer(files.config,files.map,scene,world,trees);
    const auto& enlarged=trees.instances[0];
    require(enlarged.transform[3]==inner.transform[3]&&enlarged.dimensions==inner.dimensions*1.2f,
            "Detected old tree moved its base or kept its original size");
    for (int axis=0;axis<3;++axis)
        require(enlarged.transform[axis]==inner.transform[axis]*1.2f, "Detected tree lost reflection or shear");
    require(trees.instances[1].transform==outer.transform&&trees.instances[1].boundsMin==outer.boundsMin&&
            trees.instances[1].boundsMax==outer.boundsMax&&trees.instances[1].dimensions==outer.dimensions,
            "Detected tree outside the old forest changed");
    require(forest.patches[0].detectedTrees==std::vector<std::size_t>({0,1}), "Detected trees lost forest LoD membership");
    for (const auto& tree:trees.instances) if (tree.id.rfind("shrub:",0)==0)
        require(!tree.collidable, "Generated shrub acquired a trunk collider");
}
void checkDryTreeDenominator() {
    const Fixtures files; auto doc=files.document();
    doc["patches"]=Json::array({{{"id","core"},{"polygon",{{0,0},{60,0},{60,60},{0,60},{0,0}}},
                                  {"holes",Json::array()}}});
    files.write(doc);
    const auto scene=terrainScene(); const viewer::CollisionWorld world(scene);
    viewer::TreeLayer trees;
    trees.assets.push_back({"tree",files.directory/"tree.glb",viewer::loadModel(files.directory/"tree.glb")});
    // Co-located synthetic inputs make the denominator distinguish mapped
    // trees, shrubs and the newly generated population without filling the core.
    for (int i=0;i<150;++i) {
        viewer::TreeInstance tree;
        tree.id="input-"+std::to_string(i); tree.collidable=i<100;
        tree.transform[3]={30,9,-30,1}; tree.dimensions={4,10,4};
        tree.boundsMin={28,9,-32}; tree.boundsMax={32,19,-28};
        trees.instances.push_back(tree);
    }
    const auto forest=viewer::loadForestLayer(files.config,files.map,scene,world,trees);
    const auto& patch=forest.patches.front();
    std::size_t healthy=100,primary=0;
    for (std::size_t i=patch.firstTree;i<patch.firstTree+patch.treeCount;++i) {
        const auto& tree=trees.instances[i];
        const glm::dvec2 p(tree.transform[3].x,-tree.transform[3].z);
        if (tree.id.rfind("dry:",0)==0) {
            if (tree.id.find(":companion")==std::string::npos) ++primary;
        } else if (tree.collidable&&viewer::forestContains(patch.oldForest,p)) ++healthy;
    }
    require(primary==(healthy*9+50)/100, "Dry quota must include mapped trees but exclude existing and generated shrubs");
    require(primary>=9, "Mapped trees did not contribute to the dry-tree quota");
    require(trees.instances[0].dimensions.y==12&&trees.instances[149].dimensions.y==10,
            "Dry integration changed healthy enlargement or enlarged an existing shrub");
    // Prove that failed placement also preserves the already-loaded tree layer.
    doc=files.document(); doc["patches"]=Json::array({doc["patches"][0]}); files.write(doc);
    viewer::TreeLayer blocked; blocked.assets.push_back(trees.assets.front());
    for (int x=5;x<=15;x+=2) for (int n=5;n<=15;n+=2) {
        auto tree=trees.instances.front(); tree.id="blocked-"+std::to_string(x)+":"+std::to_string(n);
        tree.transform[3]={x,x*.1f+n*.2f,-n,1}; blocked.instances.push_back(tree);
    }
    const auto before=blocked.instances;
    bool rejected=false;
    try {(void)viewer::loadForestLayer(files.config,files.map,scene,world,blocked);}
    catch (const std::runtime_error& error) {rejected=std::string(error.what()).find("Cannot place requested dry trees")!=std::string::npos;}
    require(rejected&&blocked.assets.size()==1&&blocked.instances.size()==before.size()&&
            blocked.instances.front().transform==before.front().transform,
            "Failed dry quota partially published vegetation or enlarged mapped trees");
}
}
int main() {
    try {checkPlantPaint(); checkGeometry(); checkPlacement(); checkOldForest(); checkShrubs(); checkDryTrees(); checkCropColumns(); checkPreparedShrubCover(); checkShrubConfigurationCompatibility(); checkLoader(); checkDetectedOldTrees(); checkDryTreeDenominator(); std::cout<<"Forest and crop geometry, old growth, shrubs, dry trees, placement and loader tests passed\n";}
    catch (const std::exception& e) {std::cerr<<e.what()<<'\n'; return 1;}
}
