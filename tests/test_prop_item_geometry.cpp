#include "prop_item_geometry.hpp"
#include "physics_grab.hpp"
#include "zombie_cavity_physics.hpp"
#include "zombie_gore_geometry.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
template<class Action> void rejects(Action action,const char* message) {
    try { action(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
void bodyLocalCaptureAndParkedMass() {
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::BoxLayer boxes(physics),foreign(physics);
    viewer::BoxSpawnMotion motion; motion.mass=12; motion.rotation=glm::angleAxis(.7f,glm::vec3(0,1,0));
    const std::vector<viewer::PropCollider> parts{
        {viewer::PropColliderShape::Box,{-.3f,0,0},{.2f,.3f,.1f},viewer::propMaterialId("wood"),glm::angleAxis(.4f,glm::vec3(1,0,0)),1},
        {viewer::PropColliderShape::Box,{.3f,.1f,0},{.1f,.2f,.1f},viewer::propMaterialId("cardboard"),{1,0,0,0},3}};
    const auto index=boxes.addCompound({1,2,3},parts,motion);
    const auto prop=boxes.prop(index);
    const auto capture=viewer::captureBoxPropItem(boxes,prop,"Crate");
    require(capture && capture->name=="Crate" && capture->model.massKg==12 && capture->model.parts.size()==2 &&
            capture->pose.center==glm::vec3(1,2,3),"Capturing a prop must retain body pose, mass and separate collision parts");
    require(capture->model.parts[0].center==parts[0].center && capture->model.parts[0].size==parts[0].halfExtents*2.f &&
            std::abs(glm::dot(capture->model.parts[0].rotation,parts[0].rotation))>.99999f &&
            capture->model.parts[0].material=="wood" && capture->model.parts[1].material=="cardboard",
            "Captured geometry must stay body-local and preserve rotated material-classified parts");
    require(capture->model.parts[0].massKg==3.f && capture->model.parts[1].massKg==9.f,
            "Capture must preserve component mass proportions even when volume suggests the opposite");
    require(prop.valid() && boxes.active(index) && !viewer::captureBoxPropItem(foreign,prop),
            "Capturing a borrowed prop must not change ownership or match a different owner");
    {
        viewer::PhysicsGrab grip(prop,{},180); grip.setCraftingMode(true);
        const auto held=viewer::captureBoxPropItem(boxes,prop);
        require(held->model.massKg==12 && held->model.parts[0].massKg==3.f && held->model.parts[1].massKg==9.f,
                "Temporarily kinematic Crafting props must retain their original item mass");
        grip.park();
    }
    const auto parked=viewer::captureBoxPropItem(boxes,prop);
    require(parked->model.massKg==12 && parked->model.parts[0].massKg==3.f && parked->model.parts[1].massKg==9.f,
            "Parked props must retain their component masses after the hand releases them");
    boxes.retire(index);
    require(!prop.valid() && !viewer::captureBoxPropItem(boxes,prop),"Retired props must no longer be capturable");
}
void exactVisuals() {
    viewer::Model model; model.materials.emplace_back(); model.materials[0].baseColor={.5f,.25f,.75f,1};
    auto& primitive=model.primitives.emplace_back(); primitive.material=0;
    for (const glm::vec3 point:{glm::vec3(0,0,0),{1,0,0},{0,1,0}}) {
        viewer::Vertex vertex; vertex.position=point; vertex.normal={0,0,1}; vertex.color={.4f,.8f,.2f,1};
        primitive.vertices.push_back(vertex);
    }
    primitive.indices={0,1,2};
    viewer::DrawInstance draw; draw.transform=glm::translate(glm::mat4(1),{.2f,.1f,0});
    model.draws.push_back(draw); model.draws.push_back(draw);
    model.draws.back().transform=glm::rotate(glm::mat4(1),.6f,glm::vec3(1,0,0));
    const auto frame=glm::scale(glm::mat4(1),{-2,.5f,1});
    const auto mesh=viewer::propItemVisual(model,frame);
    require(mesh.size()==6 && glm::distance(mesh[0].position,glm::vec3(frame*draw.transform*glm::vec4(0,0,0,1)))<1e-6f,
            "Capturing visuals must flatten every authored draw transform into the item frame");
    require(glm::distance(mesh[0].color,glm::vec3(.2f,.2f,.15f))<1e-6f,
            "Visual capture must retain material and per-vertex colors");
    for (std::size_t triangle=0;triangle<mesh.size();triangle+=3) {
        const auto normal=glm::normalize(glm::cross(mesh[triangle+1].position-mesh[triangle].position,
            mesh[triangle+2].position-mesh[triangle].position));
        require(glm::dot(normal,mesh[triangle].normal)>.99999f && std::abs(glm::length(mesh[triangle].normal)-1)<1e-6f,
                "Reflections and nonuniform transforms must preserve outward winding and unit normals");
    }
    model.materials[0].baseColorTexture=0;
    rejects([&] { viewer::propItemVisual(model,frame); },"Textured models must not silently lose their textures");
    model.materials[0].baseColorTexture=-1;
    rejects([&] { viewer::propItemVisual(model,glm::scale(glm::mat4(1),{0,1,1})); },"Singular visual transforms must be rejected");
    model.draws.resize(1); model.primitives[0].indices.resize(4098,0);
    rejects([&] { viewer::propItemVisual(model,frame); },"Captured visuals must obey the bounded custom mesh transport limit");
}
void cavityOwnerCleanup() {
    auto physics=std::make_shared<viewer::PhysicsWorld>(); viewer::ZombieCavityPhysics cavities(physics);
    viewer::AnimatedModel asset; viewer::ZombieWoundGeometry geometry;
    geometry.region=viewer::ZombieWoundRegion::head;
    viewer::ZombieWound wound; wound.revision=1;
    cavities.wound(0,asset,geometry,wound,glm::translate(glm::mat4(1),{0,2,0}),{});
    geometry.region=viewer::ZombieWoundRegion::torso;
    cavities.wound(1,asset,geometry,wound,glm::translate(glm::mat4(1),{5,2,0}),{});
    const auto hit=viewer::raycastPhysicsProp(physics,{0,2,1},{0,0,-1},2);
    require(hit.has_value(),"The cavity fixture must expose a normally grabbable loose prop");
    const auto captured=cavities.captureItem(hit->prop);
    require(captured && captured->acoustics=="zombie_contents",
            "Acquired loose contents must retain their soft impact profile");
    require(captured && captured->model.parts.size()==1 && captured->model.parts[0].color==glm::vec3(.55f,.34f,.37f) &&
            captured->model.massKg>0 && captured->model.mesh.size()>36 && cavities.contents().size()==8,
            "Cavity capture must preserve its organic mesh and physical box without changing the wound or its contents");
    const auto brain=cavities.contentsForIds({0},1).at(0);
    require(brain.brain() && brain.owner()==0,"Head contents must retain the brain palette when replicated");
    const auto mesh=viewer::propItemVisual(viewer::zombieCavityContents(true),brain.pieceTransform());
    require(mesh.size()==captured->model.mesh.size(),"Brain pickup changed its visual geometry");
    for (std::size_t i=0;i<mesh.size();++i) {
        const auto color=mesh[i].color;
        require(color==captured->model.mesh[i].color && color.r>1.2f*std::max(color.g,color.b) &&
                std::abs(color.g-color.b)<.045f && color.g>.075f,
                "The grey-pink brain palette must survive pickup");
    }
    require(cavities.eraseItem(hit->prop) && !hit->prop.valid() && !cavities.eraseItem(hit->prop) &&
            cavities.contents().size()==7 && cavities.contentsForIds({0},20).empty() && cavities.contentsForIds({1},20).size()==7,
            "Acquiring one cavity prop must remove only its owned body and omit it from rendered and replicated contents");
    wound.revision=2; geometry.region=viewer::ZombieWoundRegion::head;
    cavities.wound(0,asset,geometry,wound,glm::translate(glm::mat4(1),{0,2,0}),{});
    require(cavities.contents().size()==7,"Later wound geometry updates must not respawn an acquired loose prop");
}
void ropeSurface() {
    const auto rope=viewer::zombieRopeSegment();
    const auto& vertices=rope.primitives.at(0).vertices;
    require(!vertices.empty(),"Rope mesh missing");
    for (const auto& vertex:vertices) {
        require(vertex.color==vertices.front().color,"Rope segments must have a uniform colour");
        require(std::abs(vertex.position.y)>.4f,"Rope shaft must be uninterrupted between the rounded ends");
    }
}
void torsoContentsVisuals() {
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::ZombieCavityPhysics cavities(physics);
    viewer::ZombieWound wound; wound.revision=1;
    viewer::ZombieWoundGeometry torso;
    torso.region=viewer::ZombieWoundRegion::torso;
    cavities.wound(0,{},torso,wound,glm::mat4(1),{});
    const auto contents=cavities.contentsForIds({0},7);
    require(contents.size()==7 && contents.back().rope() && contents==cavities.contents() &&
            cavities.contentsForIds({0},6).empty(),"Local and replicated visuals must include the complete torso");
    const auto model=viewer::zombieCavityContents();
    const glm::vec3 box(.075f,.09f,.075f);
    for (const auto& pose:contents) {
        if (pose.rope()) continue;
        const auto transform=pose.pieceTransform();
        require(glm::determinant(glm::mat3(transform))>0,"Torso variants must preserve face winding");
        const auto center=glm::vec3(transform[3]);
        const auto hit=viewer::raycastPhysicsProp(physics,center+glm::vec3(0,0,1),{0,0,-1},2);
        require(hit && glm::distance(hit->prop.center(),center)<1e-6f,
                "The visual must stay centered on its grabbable body");
        const auto item=cavities.captureItem(hit->prop);
        require(item && item->model.parts.size()==1 && item->model.parts[0].size==box &&
                std::abs(item->model.massKg-.354375f)<1e-5f,
                "Larger torso visuals must leave the box shape and mass intact");
        const auto& mesh=item->model.mesh;
        const auto displayed=viewer::propItemVisual(model,transform);
        require(!mesh.empty() && mesh.size()==displayed.size(),"Pickup lost torso geometry");
        for (std::size_t i=0;i<mesh.size();++i)
            require(glm::distance(center+mesh[i].position,displayed[i].position)<1e-6f &&
                    mesh[i].color==displayed[i].color,"Pickup must preserve the rendered size and colours");

        // Compare the front-facing triangle area with the old box face.
        // A bounding box alone misses the taper and the crease between lobes.
        float area=0;
        for (std::size_t i=0;i<mesh.size();i+=3) {
            const auto a=mesh[i].position;
            const auto cross=glm::cross(mesh[i+1].position-a,mesh[i+2].position-a);
            if (cross.z>0) area+=.5f*cross.z;
        }
        require(area>.8f*box.x*box.y && area<1.5f*box.x*box.y,
                "Each torso shape should cover roughly the old box face");
    }
    const auto first=viewer::raycastPhysicsProp(physics,contents[0].center+glm::vec3(0,0,1),{0,0,-1},2);
    require(first && cavities.eraseItem(first->prop),"Failed to acquire first torso piece");
    const auto remaining=cavities.contentsForIds({0},7);
    require(remaining.size()==6 && remaining.front()==contents[5] && remaining.back()==contents[6],
            "Swapping the last rigid body into the empty slot must preserve its identity, shape and rope");
}
}
int main() {
    try {
        bodyLocalCaptureAndParkedMass(); exactVisuals(); cavityOwnerCleanup(); torsoContentsVisuals(); ropeSurface();
        std::cout<<"Physical prop item geometry, visual capture and cavity acquisition checks passed\n";
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
}
