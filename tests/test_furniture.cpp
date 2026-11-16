#include "furniture.hpp"
#include "inventory/item_mass.hpp"
#include "item_model_geometry.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
bool close(float a, float b) { return std::abs(a-b) < 1e-5f; }
bool solid(const viewer::Item& item, glm::vec3 point) {
    for (const auto& part : item.inventory().model.parts) {
        const auto local = glm::inverse(part.rotation)*(point-part.center);
        if (glm::all(glm::lessThanEqual(glm::abs(local), part.size*.5f))) return true;
    }
    return false;
}

void exactBoxModels() {
    std::set<std::string> ids;
    for (const auto kind : {viewer::FurnitureKind::Sofa, viewer::FurnitureKind::DiningTable,
                           viewer::FurnitureKind::Chair, viewer::FurnitureKind::Bed,
                           viewer::FurnitureKind::KitchenCupboard, viewer::FurnitureKind::Pillow}) {
        const auto& item = viewer::furnitureItem(kind);
        const auto& inventory = item.inventory();
        const auto& config = inventory.model;
        require(ids.insert(item.id()).second && item.id().rfind("furniture_",0)==0,
            "Furniture definitions need distinct catalog IDs");
        require(!item.custom() && item.prototype()==item.id() && !item.crafted(),
            "Furniture must use native catalog replication without custom model payloads");
        require(inventory.type=="equipment" && !inventory.stackable && inventory.maxStack==1 &&
                inventory.width>0 && inventory.height>0 && !inventory.name.empty(),
            "Furniture must have a named, nonstackable inventory definition");
        require(config.mesh.empty() && !config.parts.empty() && config.parts.size()<=64,
            "Furniture must render directly from its physical box parts");
        const auto masses = viewer::itemPartMasses(config);
        float total = 0;
        std::set<std::string> names;
        for (std::size_t index=0; index<config.parts.size(); ++index) {
            const auto& part = config.parts[index];
            require(part.shape==viewer::ItemModelShape::Box && part.massKg && *part.massKg>0 &&
                    names.insert(part.name).second && !part.material.empty(),
                "Furniture needs unique solid box parts with explicit physical masses");
            require(glm::all(glm::greaterThan(part.size,glm::vec3(0))) &&
                    glm::all(glm::greaterThanEqual(part.color,glm::vec3(0))) &&
                    glm::all(glm::lessThanEqual(part.color,glm::vec3(1))),
                "Furniture dimensions or flat material colors are invalid");
            total += masses[index];
        }
        require(close(total,config.massKg),"Furniture component masses must sum to the body's mass");
        const auto model = viewer::buildItemModel(config);
        require(close(model.boundsMin.y,0),"Furniture must rest on its local Y=0 floor");
        require(model.textures.empty() && model.images.empty(),"Furniture must not depend on textures");
        require(model.primitives.size()==config.parts.size() && model.draws.size()==config.parts.size(),
            "Each physical furniture box must render as exactly one primitive");
        for (std::size_t index=0; index<config.parts.size(); ++index) {
            const auto& part = config.parts[index];
            const auto& primitive = model.primitives[index];
            require(primitive.indices.size()==36 && model.draws[index].name==part.name,
                "Furniture visuals must retain complete named box surfaces");
            require(model.materials.at(primitive.material).baseColorTexture==-1,
                "Furniture parts must use flat colors");
            for (const auto& vertex : primitive.vertices) {
                const auto corner = glm::inverse(part.rotation)*(vertex.position-part.center);
                require(glm::all(glm::lessThan(glm::abs(glm::abs(corner)-part.size*.5f),glm::vec3(1e-5f))),
                    "A rendered furniture corner differs from its physical box");
            }
        }
        const auto transferred = item.renamed("transferred_furniture");
        require(!transferred.custom() && transferred.prototype()==item.id() &&
                viewer::itemModelGeometryKey(transferred.inventory().model)==viewer::itemModelGeometryKey(config),
            "Renamed furniture instances must preserve their catalog model");
    }
}

void adultScaleAndOpenSpaces() {
    const auto size = [](viewer::FurnitureKind kind) {
        const auto bounds = viewer::itemModelBounds(viewer::furnitureItem(kind).inventory().model);
        return bounds.maximum-bounds.minimum;
    };
    const auto sofa = size(viewer::FurnitureKind::Sofa);
    require(sofa.x>1.7f && sofa.x<2.2f && sofa.y>.7f && sofa.y<1.0f,
        "The sofa must accommodate two adults at ordinary seat scale");
    const auto table = size(viewer::FurnitureKind::DiningTable);
    require(table.x>1.2f && table.z>.7f && table.y>.70f && table.y<.85f,
        "The table must have an adult dining height and usable tabletop");
    const auto chair = size(viewer::FurnitureKind::Chair);
    require(chair.x>.40f && chair.x<.60f && chair.y>.8f && chair.y<1.1f,
        "The chair must retain adult seat width and back height");
    const auto bed = size(viewer::FurnitureKind::Bed);
    require(bed.x>1.4f && bed.x<1.8f && bed.z>2.0f && bed.z<2.3f,
        "The double bed must fit an adult mattress");
    const auto cupboard = size(viewer::FurnitureKind::KitchenCupboard);
    require(cupboard.y>.8f && cupboard.y<1.0f && cupboard.z>.5f && cupboard.z<.75f,
        "The cupboard must match domestic counter height and depth");

    const auto& tableItem = viewer::furnitureItem(viewer::FurnitureKind::DiningTable);
    require(!solid(tableItem,{0,.35f,0}) && solid(tableItem,{0,.725f,0}),
        "The dining table needs empty knee space beneath its solid tabletop");
    const auto& chairItem = viewer::furnitureItem(viewer::FurnitureKind::Chair);
    require(!solid(chairItem,{0,.2f,0}) && solid(chairItem,{0,.45f,0}) &&
            !solid(chairItem,{0,.68f,-.1875f}) && solid(chairItem,{0,.74f,-.1875f}),
        "The chair must retain open space below its seat and between its back slats");
    const auto& bedItem = viewer::furnitureItem(viewer::FurnitureKind::Bed);
    require(!solid(bedItem,{0,.2f,0}) && solid(bedItem,{0,.46f,0}),
        "The bed must have clearance beneath a supported solid mattress");
    int mattresses = 0;
    for (const auto& part : bedItem.inventory().model.parts) {
        if (part.material=="fiber") {
            require(part.name=="mattress", "Bedding must not be baked into the bed frame");
            ++mattresses;
        }
    }
    require(mattresses==1,"The bed must have exactly one mattress and a separate pillow item");
    const auto& pillow = viewer::furnitureItem(viewer::FurnitureKind::Pillow);
    require(pillow.inventory().model.parts.size()==1 && size(viewer::FurnitureKind::Pillow).y<.2f,
        "The independently movable pillow must remain a small rigid box");
}
} // namespace

int main() {
    try {
        exactBoxModels();
        adultScaleAndOpenSpaces();
        std::cout << "Furniture geometry and catalog checks passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
