#include "renderer.hpp"
#include "collision_world.hpp"
#include "vehicle_layer.hpp"
#include "vehicle_appearance.hpp"
#include "vehicle_road_fixture.hpp"
#include "vehicle_interior.hpp"
#include "player_seated.hpp"
#include "vehicle_paint.hpp"
#include "vehicle_finish.hpp"
#include "physics_world.hpp"
#include "interior_fixture.hpp"
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/intersect.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <tuple>

namespace {
void require(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
void lookAt(viewer::Camera& camera,glm::vec3 eye,glm::vec3 target) {
    camera.setPosition(eye); const auto d=target-eye;
    camera.setOrientation(glm::degrees(std::atan2(d.z,d.x)),glm::degrees(std::atan2(d.y,glm::length(glm::vec2(d.x,d.z)))));
}
std::vector<unsigned char> pixels() {
    std::vector<unsigned char> result(960*640*4);
    glReadBuffer(GL_COLOR_ATTACHMENT0);glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,960,640,GL_RGBA,GL_UNSIGNED_BYTE,result.data());
    return result;
}
void equivalent(const std::vector<unsigned char>& a,const std::vector<unsigned char>& b) {
    std::size_t different=0;
    for(std::size_t i=0;i<a.size();++i) if(std::abs(int(a[i])-int(b[i]))>3) ++different;
    require(different<a.size()/1000,"Vehicle images differ beyond rasterization tolerance");
}
void move(viewer::VehicleLayer& cars,std::size_t id,glm::vec3 delta) {
    auto pose=cars.pose(id);pose.chassis.center+=delta;
    for(auto& wheel:pose.wheels) wheel[3]+=glm::vec4(delta,0);
    cars.setPose(id,pose,{});
}
void paintChecks(std::vector<viewer::Model>& levels,const viewer::VehicleConfig& type) {
    if (type.id=="toyota_corolla_1999") {
        // A custom pack may use a single image for both body and cutout glass.
        // Do not repurpose its alpha channel, even on the opaque draws.
        std::vector<viewer::Model> shared{levels.front()};
        auto glass = shared[0].materials.front();
        glass.alphaMode = "MASK";
        shared[0].materials.push_back(glass);
        require(viewer::prepareVehiclePaint(shared,type)==0 &&
                shared[0].images.front().rgba==levels.front().images.front().rgba,
                "Paint masks must not overwrite shared opacity");
    }
    const auto materials = levels.front().materials;
    const bool corolla = type.id=="toyota_corolla_1999";
    const auto before = corolla ? levels.front().images.front().rgba : std::vector<std::uint8_t>{};
    const float luma = viewer::prepareVehiclePaint(levels,type);
    require(luma>0 && luma<1,"No body paint detected");
    if (corolla) {
        const auto& atlas = levels.front().images.front();
        const auto changes = [&](int x,int y,int width,int height) {
            std::size_t changed=0;
            for (int i=y;i<y+height;++i) for (int j=x;j<x+width;++j) {
                const auto k=4*(i*atlas.width+j);
                for (int c=0;c<3;++c) changed+=std::abs(int(before.at(k+c))-int(atlas.rgba.at(k+c)))>8;
            }
            return changed;
        };
        require(!changes(84,202,78,17),"Repainting the Corolla changed the plate artwork");
        require(changes(270,179,30,20)>300 && changes(390,352,40,40)>600,
                "The old lamp or wheel photograph survived the atlas pass");
        require(levels[1].images.front().rgba==atlas.rgba,"A matching LoD lost the painted atlas");
    }
    if (type.id=="ford_focus_2005" || type.id=="japanese_kei_truck_1990s") {
        const auto& atlas=levels.front().images.front();
        const bool focus=type.id=="ford_focus_2005";
        const int row=focus ? 698 : 50, center=focus ? 201 : 64;
        for (int x=center-15; x<=center+15; ++x) {
            const auto i=4*(row*atlas.width+x);
            require(atlas.rgba.at(i+3)==0 && atlas.rgba.at(i+2)>atlas.rgba.at(i)+24 &&
                    atlas.rgba.at(i)==atlas.rgba.at(4*(row*atlas.width+center)),
                    "Photographic reflections or paint remain on the windshield");
        }
    }
    const auto tint = [&](std::size_t id){ return viewer::vehiclePaintTint(id,type.id,luma); };
    require(tint(0)==glm::vec3(0) && tint(1)!=glm::vec3(0) && tint(1)!=tint(2),
            "The original and distinct paint variants must be available");
    std::set<std::tuple<float,float,float>> swatches;
    std::set<unsigned> originalWear;
    int originals = 0;
    for (std::size_t id = 0; id < 100; ++id) {
        const auto color = tint(id);
        const auto wear = viewer::vehicleWeathering(id,type.id);
        require(wear > 0 && wear < 64, "Weathering must fit beside lamp and damage bits");
        if (color == glm::vec3(0)) {
            ++originals;
            originalWear.insert(wear);
        } else swatches.emplace(color.r,color.g,color.b);
    }
    require(originals == 20 && swatches.size() == (type.id == "ural_4320" ? 4u : 8u),
            "Each vehicle type must retain the full paint palette and original finishes");
    require(originalWear.size() > 5, "Weathering must vary even on cars with identical paint");
    int body = -1;
    for (const auto& model : levels) {
        int selected = -1;
        for (std::size_t i=0; i<materials.size(); ++i) {
            const auto& m = model.materials[i];
            if (m.alphaMode!="OPAQUE") {
                require(m.baseColor==materials[i].baseColor,"Glass opacity changed during paint detection");
            } else if (m.baseColor.a>0) {
                require(selected<0,"Body paint spread to another material");
                selected = static_cast<int>(i);
            }
        }
        require(selected>=0 && (body<0 || selected==body),"Paint material changed between LoDs");
        body = selected;
        const auto texture = model.materials[body].baseColorTexture;
        if (texture<0) continue;
        const auto& atlas = model.images.at(model.textures.at(texture).image);
        const auto mask = [&](int x,int y) {
            return atlas.rgba.at(4*((y*atlas.height/256)*atlas.width+x*atlas.width/256)+3);
        };
        if (type.id=="toyota_corolla_1999")
            require(mask(207,118)>220 && mask(60,138)<10 && mask(204,182)<10 && mask(142,92)<10,
                    "Corolla paint must spare the glass, alloy and front lamp");
        if (type.id=="volkswagen_golf_v_2006")
            require(mask(197,57)>220 && mask(86,233)<10,"Golf blue glass was mistaken for blue paint");
        if (type.id=="suzuki_swift_2024")
            require(mask(5,5)>240 && mask(207,92)<10,"Swift brake lens took on body paint");
        if (type.id=="skoda_octavia_2001")
            require(mask(45,50)>220 && mask(8,38)<10,"Octavia rear plate took on body paint");
        if (type.id=="fiat_126p_maluch_tuned")
            require(mask(60,63)>220 && mask(194,27)<10,"The racing stripes must keep their color");
        if (type.id=="ural_4320")
            require(mask(158,205)>200 && mask(202,98)<10 && mask(230,228)<10,
                    "Truck paint must spare the canvas and wheels");
    }
}
// Compare the painted pixels directly, independently of the renderer's fingerprints.
struct VehicleTextures {
    std::set<std::tuple<int,int,int,int,int,int,std::vector<std::uint8_t>>> unique;
    std::set<std::vector<std::uint8_t>> finishes; // Linear masks cannot alias sRGB atlases.
    std::size_t count() const { return unique.size()+finishes.size(); }
    std::size_t slots = 0;
    void add(const viewer::Model& model) {
        for (const auto& texture : model.textures) {
            const auto& image = model.images.at(texture.image);
            unique.emplace(image.width,image.height,texture.minFilter,texture.magFilter,
                           texture.wrapS,texture.wrapT,image.rgba);
            ++slots;
        }
    }
};
void checkFinishMask(const viewer::VehicleConfig& type,const viewer::RollingWheels& wheels,
                     VehicleTextures* textures) {
    auto finish=viewer::bakeVehicleFinish(type,&wheels);
    auto& image=finish.image;
    require(image.width>0 && image.height>0 && image.rgba.size()==4u*image.width*image.height,
            "Missing vehicle finish pixels");
    int oxidized=0, chipped=0;
    for (int y=0;y<image.height;++y) for (int x=0;x<image.width;++x) {
        const auto* p=&image.rgba[4*(y*image.width+x)];
        if (y>image.height*9/10)
            require(!p[0] && !p[1] && !p[2],"Wheel damage or dirt reached the roof");
        oxidized+=p[1]>90;
        chipped+=p[2]>100;
    }
    require(oxidized>10 && chipped>10,"Empty oxide or scratch layer");
    // Sample above the *actual* tire on each axle, including both rear truck hubs.
    for (std::size_t i=1;i<wheels.mounts.size();i+=2) {
        const auto center=type.wheels[i<4?i:3]+wheels.mounts[i].offset;
        const int x=int((center.z*finish.mapping.x+finish.mapping.z)*image.width);
        const int y=int(((center.y+type.tireRadius)*finish.mapping.y+finish.mapping.w)*image.height);
        int dust=0;
        for (int k=-3;k<=3;++k) dust+=image.rgba.at(4*(y*image.width+x+k));
        require(dust>7*65,"Dirt missed a wheel arch");
    }
    if (textures) {
        textures->finishes.insert(std::move(image.rgba));
        ++textures->slots;
    }
}
void checkTires(const viewer::Model& model,const viewer::VehicleConfig& type) {
    // Measure indexed tread vertices before the renderer substitutes rounded
    // tires. Alloy rims can extend beyond the sidewalls on either side.
    struct Bounds { glm::vec3 low{10}, high{-10}; };
    std::array<Bounds,4> tires;
    for (const auto& draw:model.draws) {
        if (draw.name=="vehicle-wheel-rim" ||
            (!isVehicleWheelDraw(draw) && draw.name!="vehicle-wheel-rolling")) continue;
        const auto& mesh=model.primitives.at(draw.primitive);
        for (auto index:mesh.indices) {
            const auto p=glm::vec3(draw.transform*glm::vec4(mesh.vertices.at(index).position,1));
            auto& box=tires[(p.z>0 ? 2 : 0)+(p.x>0)];
            box.low=glm::min(box.low,p);
            box.high=glm::max(box.high,p);
        }
    }
    const glm::vec3 half(type.tireWidth*.5f,type.tireRadius,type.tireRadius);
    for (std::size_t i=0;i<tires.size();++i)
        require(glm::distance(tires[i].low,type.wheels[i]-half)<.0002f &&
                glm::distance(tires[i].high,type.wheels[i]+half)<.0002f,
                "Tire is oval, off its hub or above the road");
}
void checkPassengerFit(const viewer::Model& model, const viewer::VehicleConfig& type) {
    const auto* fit = viewer::vehicleAppearance(type.id);
    require(fit != nullptr, "Missing lamp fit");
    for (int side : {-1, 1}) {
        const auto lamp = type.headlights[side > 0];
        require(std::abs(lamp.x - fit->centerX - side * fit->headlight.x) < .001f &&
                std::abs(lamp.y - fit->headlight.y) < .001f && lamp.z < -type.dimensions.z * .5f,
                "Headlight beam missed the fitted lens");
    }

    // Measure the loaded car on triangle ground. A correct local bounding
    // box alone would miss a second ride-height offset or a sagging chassis.
    vehicle_fixture::Road road(type);
    const auto pose = road.cars.pose(0).chassis;
    float roof = 0;
    for (const auto& draw : model.draws) {
        const auto& mesh = model.primitives.at(draw.primitive);
        for (auto index : mesh.indices) {
            const auto p = glm::vec3(draw.transform * glm::vec4(mesh.vertices[index].position, 1));
            roof = std::max(roof, (pose.center + pose.rotation * p).y);
        }
    }
    require(std::abs(roof - type.dimensions.y) < .008f, "Settled roof height differs from the reference");
}
// Test the driver's animated head against the actual panels, including
// the roof edge when looking down toward the door and leaning left.
std::vector<glm::vec3> driverHead(const viewer::PlayerSeatFit& fit) {
    viewer::VehiclePose pose{};
    pose.chassis.center=glm::vec3(0);
    pose.chassis.rotation=glm::quat(1,0,0,0);
    pose.wheels.fill(glm::rotate(glm::mat4(1),-glm::half_pi<float>(),glm::vec3(0,0,1)));
    std::vector<glm::vec3> points;
    for (auto look : {glm::vec3(-1,-1,0),glm::vec3(0,1,-.5f),glm::vec3(0,0,-1)}) {
        for (auto lean : {-1.f,0.f}) {
            const auto poseBones=viewer::vehiclePlayerSkinMatrices(pose,{},fit,true,glm::normalize(look),lean);
            const auto& head=poseBones[viewer::playerRig::head];
            // Forehead, crown, temple and back of the skull in the standing rig.
            for (auto p : {glm::vec3(0,1.76f,.155f),glm::vec3(0,1.80f,.073f),
                           glm::vec3(.086f,1.68f,.063f),glm::vec3(0,1.703f,-.044f)})
                points.emplace_back(head*glm::vec4(p,1));
        }
    }
    return points;
}
bool validateAssets(const std::filesystem::path& models,const viewer::VehicleConfig& type,
                    VehicleTextures* textures = nullptr) {
    auto levels=viewer::loadVehicleLods(models,type.id,&type);
    require(levels.size()==4,"Prepared asset type failed validation");
    if (!type.cabin) checkPassengerFit(levels.front(), type);
    paintChecks(levels,type);
    // The render copies lose interior obstructions before wheel batching.
    const auto indexCount=[](const viewer::Model& model) {
        std::size_t n=0;
        for (const auto& mesh:model.primitives) n+=mesh.indices.size();
        return n;
    };
    std::vector<std::size_t> original;
    for (const auto& level:levels) original.push_back(indexCount(level));
    const auto fits=viewer::loadPlayerSeatFits(models.parent_path().parent_path()/"player/seats.json");
    const auto fit=fits.find(type.id);
    require(fit!=fits.end(),"Missing vehicle seat fit");
    const auto interior=viewer::prepareVehicleInterior(type,levels,fit->second);
    const auto head=driverHead(fit->second);
    const auto eyePosition=type.seats.front().eyePosition;
    const auto checkHead=[&](glm::vec3 a,glm::vec3 b,glm::vec3 c) {
        if (std::max({a.y,b.y,c.y})<eyePosition.y-.25f) return;
        for (auto ray : head) {
            glm::vec2 uv;
            float t;
            require(!glm::intersectRayTriangle(eyePosition,ray,a,b,c,uv,t) || t<=0 || t>1,
                    "Driver head crosses glass, roof or seat");
        }
    };
    if (interior) {
        const auto& mesh=interior->cabin;
        for (std::size_t j=0; j<mesh.indices.size(); j+=3)
            checkHead(mesh.vertices[mesh.indices[j]].position,mesh.vertices[mesh.indices[j+1]].position,
                      mesh.vertices[mesh.indices[j+2]].position);
    }
    if (!type.cabin) checkTires(levels.front(),type);
    if (type.id!="ural_4320") { // The Ural has an open windshield.
        // The fitted front eyes must be inside the actual roof and behind
        // the glass, including on shells with a single-sided windshield.
        for (std::size_t i=0; i<type.seats.size(); ++i) {
            const auto eye=type.seats[i].eyePosition;
            const auto& model=levels.front();
            float front=10,roof=10;
            for (const auto& draw:model.draws) {
                if (isVehicleWheelDraw(draw)) continue;
                const auto& mesh=model.primitives.at(draw.primitive);
                for (std::size_t j=0; j<mesh.indices.size(); j+=3) {
                    const auto point=[&](int k) {
                        return glm::vec3(draw.transform*glm::vec4(mesh.vertices[mesh.indices[j+k]].position,1));
                    };
                    const auto a=point(0),b=point(1),c=point(2);
                    if (i==0) checkHead(a,b,c);
                    glm::vec2 uv;
                    float t;
                    if (i<2 && glm::intersectRayTriangle(eye,glm::vec3(0,0,-1),a,b,c,uv,t) && t>0) front=std::min(t,front);
                    if (glm::intersectRayTriangle(eye,glm::vec3(0,1,0),a,b,c,uv,t) && t>0) roof=std::min(t,roof);
                }
            }
            require(roof>.135f && roof<.45f,"Seated head intersects or misses the roof");
            if (i<2) require(front>.26f && front<1.f,"Front seat intersects or misses the windshield");
        }
    }
    const bool obstructed=type.id=="suzuki_swift_2024" || type.id=="mercedes_benz_s_500_1995" ||
                          type.id=="volvo_v70";
    for (std::size_t i=0; i<levels.size(); ++i) {
        const auto removed=original[i]-indexCount(levels[i]);
        require(obstructed && i<2 ? removed>0 && removed<=18 : removed==0,
                "Unexpected changes to the vehicle shell while fitting an interior");
    }
    if (textures) for (const auto& level : levels) textures->add(level);
    if(type.id=="ural_4320") for(const auto& level:levels) {
        std::size_t triangles=0;
        for(const auto& primitive:level.primitives) triangles+=primitive.indices.size()/3;
        require(triangles>0 && triangles<=3000,"Ural mesh exceeds its 3000-triangle budget");
    }
    for (std::size_t i=1;i<levels.size();++i)
        for (const auto& draw : levels[i].draws)
            require(draw.name.find("vehicle-wheel-")!=0,"A distant vehicle has separate wheel draws");
    auto& near = levels.front();
    const auto draws = near.draws.size();
    const auto indices=indexCount(near);
    const auto rolling=viewer::prepareRollingWheels(near,type);
    const bool truck=type.id=="ural_4320";
    require(rolling && rolling->mounts.size()==(truck ? 6u : 4u),
            "Missing road wheel or invalid fit. Rebuild the vehicle LoDs");
    checkFinishMask(type,*rolling,textures);
    // Measure against the indexed LOD0 tires even if physics and rendering
    // run separately. Allow small size differences on asymmetric models.
    for (std::size_t i=0; i<rolling->mounts.size(); ++i) {
        const auto offset = rolling->mounts[i].offset;
        const float dz = truck && i>=2 ? (i<4 ? -.7f : .7f) : 0.f;
        require(std::abs(offset.x)<.001f && std::abs(offset.z-dz)<.001f && std::abs(offset.y)<.016f,
                "Tire contact missed a visible hub");
        if (rolling->rounded) {
            const auto& tire = rolling->rounded->tires[i];
            require(std::abs(type.tireRadius-tire.radius)<.016f &&
                    std::abs(type.tireWidth-2*tire.halfWidth)<.005f, "Tire missed the visible tread");
        }
    }
    if (rolling->rounded) {
        const auto& profile = *rolling->rounded;
        for (std::size_t i=0; i<profile.tires.size(); ++i) {
            const auto& mount = rolling->mounts[i];
            const auto center = type.wheels[i]+mount.offset;
            require(glm::distance(center,profile.tires[i].center)<.0002f &&
                    std::abs(center.y-profile.tires[1].radius*mount.radiusScale+viewer::vehiclePivotHeight)<.0002f,
                    "Instanced tire lost its hub alignment or ground contact");
        }
        if (type.id=="lada_2107")
            require(profile.cap.size()==5*3,"The Lada must instance a five-triangle hubcap");
        const auto meshes = viewer::roundedVehicleWheel(profile);
        if (type.id=="suzuki_swift_2024")
            require(meshes.size()==2 && profile.cap.size()==87*3 && rolling->frontWheelWell.w>0,
                    "The Swift lost its modeled rim, lamp map or wheel opening");
        if (type.id=="opel_corsa_b" || type.id=="volkswagen_passat_b8" || type.id.find("fiat_126p")==0)
            require(meshes.size()==1 && !profile.cap.empty() && meshes[0].indices.size()>profile.cap.size(),
                    "The alloy and tire should share one complete wheel mesh");
        return true;
    }
    const auto mesh=viewer::rollingWheelMesh(*rolling);
    if (!truck) {
        glm::vec3 low(10), high(-10);
        for (auto index : mesh.indices) {
            const auto p = mesh.vertices.at(index).position;
            low = glm::min(low,p);
            high = glm::max(high,p);
        }
        for (const auto& mount : rolling->mounts)
            require(std::abs(type.tireRadius-(high.y-low.y)*mount.radiusScale*.5f)<.016f &&
                    std::abs(type.tireWidth-(high.x-low.x)*mount.widthScale)<.005f,
                    "Atlas tire contact missed the visible tread");
    }
    std::size_t rejoined = 0;
    for (const auto& part : near.primitives) rejoined += part.indices.size();
    require(near.draws.size()+1==draws && near.primitives.size()==near.draws.size() && rejoined==indices,
            "Stationary wheels must rejoin their chassis without losing other materials");
    const auto triangles=(rolling->bodyIndices+rolling->mounts.size()*mesh.indices.size())/3;
    if (truck) {
        require(near.draws.size()==1 && indices==3000*3 && triangles<=3800,"Unexpected truck budget");
        require(std::abs(rolling->mounts[2].offset.z+.7f)<.001f && std::abs(rolling->mounts[4].offset.z-.7f)<.001f,
                "Rear wheels are not centered about the bogie");
    } else {
        require(triangles<=indices/3,"Instancing the atlas wheel added geometry");
        if (type.id=="volkswagen_golf_mk1_1983")
            require(near.draws.size()==1 && triangles==904 &&
                    std::abs(type.wheels[2].z+rolling->mounts[2].offset.z-1.3207f)<.001f,
                    "Golf wheel lost its original budget or arch alignment");
    }
    return false;
}
void rollingChecks(viewer::Renderer& renderer,viewer::VehicleLayer& cars,const std::filesystem::path& output,
                   bool rounded) {
    const auto& type=cars.config(0);
    viewer::Camera camera;
    lookAt(camera,{6,2,-4},{0,1,0});
    renderer.render(camera);
    const auto parked=pixels();
    const auto idle=renderer.vehicleStats();
    require(!idle.posedWheelCars && idle.residentWheelSets==std::size_t(rounded),
            "Neutral cars must allocate only the existing rounded tires");
    const auto activeDraws=idle.drawCalls+(rounded ? 0u : 1u);
    const auto parkedBodyDraws=idle.drawCalls-1; // One shared patch draw, independent of car count.
    const auto glass=idle.transparentDrawCalls;
    const auto poseCar=[&](std::size_t id,float angle) {
        auto pose=cars.pose(id);
        for (int i=0;i<4;++i) {
            auto& wheel=pose.wheels[i];
            // A replicated wheel-only update, including independent suspension.
            if (i<2) wheel=glm::rotate(wheel,angle,glm::vec3(-1,0,0));
            wheel=glm::rotate(wheel,.72f,glm::vec3(0,1,0));
            if (i==1) wheel[3].y+=.035f;
        }
        cars.setPose(id,pose,{});
    };
    poseCar(0,.35f);
    renderer.render(camera);
    const auto moving=pixels();
    require(moving!=parked && renderer.vehicleStats().posedWheelCars==1 &&
            renderer.vehicleStats().wheelUploads==std::size_t(!rounded) && renderer.vehicleStats().drawCalls==activeDraws,
            "Wheel-only update must move tires without adding per-wheel draws");
    renderer.writeScreenshot(output/(type.id+"-rolling.ppm"));
    renderer.setVehicleInstancing(false);renderer.render(camera);equivalent(moving,pixels());
    renderer.setVehicleInstancing(true);
    renderer.setSurfaceBuffer(true);renderer.render(camera);
    require(renderer.sceneStats().surfaces.vehicleDraws+glass+1==activeDraws && renderer.vehicleStats().posedWheelCars==1,
            "Surface buffer lost animated wheels");
    renderer.setSurfaceBuffer(false);
    auto spun=cars.pose(0);
    for (auto& wheel : spun.wheels) wheel=glm::rotate(wheel,.47f,glm::vec3(0,1,0));
    cars.setPose(0,spun,{});
    renderer.render(camera);
    require(pixels()!=moving && !renderer.vehicleStats().wheelUploads && renderer.vehicleStats().drawCalls==activeDraws,
            "Spin alone must turn the fitted rims without rebuilding the wheel mesh");
    renderer.setSkipHighestDetail(true); renderer.render(camera); renderer.render(camera);
    require(!renderer.vehicleStats().posedWheelCars && !renderer.vehicleStats().residentWheelSets,
            "LOD1 must release animated wheels");
    renderer.setSkipHighestDetail(false); renderer.render(camera);
    require(renderer.vehicleStats().wheelUploads==1,"Returning to LOD0 must restore one wheel mesh");
    cars.add({-4,.8f,0});poseCar(1,-.28f);
    lookAt(camera,{0,4,-10},{-2,1,0});
    renderer.setShadows(true);renderer.render(camera);
    require(renderer.vehicleStats().drawCalls==activeDraws+glass && renderer.vehicleStats().posedWheelCars==2 &&
            renderer.vehicleStats().wheelUploads==0,"Wheel calls or uploads grew with the number of cars");
    const auto two=pixels();
    renderer.setVehicleInstancing(false);renderer.render(camera);equivalent(two,pixels());
    renderer.setVehicleInstancing(true);renderer.setShadows(false);
    renderer.setVehicleDistanceDetail(false);
    cars.add({4,.8f,0});
    renderer.render(camera);
    const auto mixedDraws = activeDraws+glass+(rounded ? glass : parkedBodyDraws);
    require(renderer.vehicleStats().drawCalls==mixedDraws && renderer.vehicleStats().posedWheelCars==2,
            "Mixed parked and moving cars duplicated or lost the original tires");
    lookAt(camera,{0,3,-30},{0,1,0});renderer.render(camera);renderer.render(camera);
    require(!renderer.vehicleStats().residentWheelSets && !renderer.vehicleStats().posedWheelCars &&
            !renderer.vehicleStats().roundedWheelCars && !renderer.vehicleStats().wheelUploads,
            "Forced LOD0 kept distant wheels active");
    if (!rounded)
        require(renderer.vehicleStats().drawCalls==parkedBodyDraws+2*glass,"Distant atlas lost its shared draw");
    renderer.setVehicleDistanceDetail(true);
}
void frontLights(viewer::Renderer& renderer,viewer::VehicleLayer& car,const std::filesystem::path& output) {
    renderer.setFlashlight(false);
    renderer.setNight(true);
    const auto& type = car.config(0);
    viewer::Camera camera;
    lookAt(camera,{0,1.1f,-type.dimensions.z*.5f-3.1f},{0,1,0});
    renderer.updateVehicles(car);
    renderer.render(camera);
    const auto off=pixels();
    renderer.updateVehicles(car, {}, {0});
    renderer.render(camera);
    const auto on=pixels();
    renderer.writeScreenshot(output/(type.id+"-front.ppm"));
    // The projected beam can make the foreground as bright as the lenses.
    // Start at the row where the ground meets the front of the car.
    const auto ground = camera.projection(960.f/640) * camera.view() * glm::vec4(0,0,-type.dimensions.z*.5f,1);
    const int firstRow = int((1.f + ground.y/ground.w) * 320);
    require(firstRow >= 0 && firstRow < 640, "Front of the car must be in frame");
    const auto bright = [&](const auto& image) {
        std::array<int,2> count{}, horizontal{};
        for (std::size_t i=firstRow*960*4;i<image.size();i+=4) {
            if (image[i]>230 && image[i+1]>220 && image[i+2]>200 && image[i]>off[i]+90) {
                const int x = int((i/4)%960);
                const int side = x < 480 ? 0 : 1;
                ++count[side];
                horizontal[side] += std::abs(x-480);
            }
        }
        require(count[0]>10 && count[1]>10,"Front lenses did not emit on both sides");
        // The Mk1's round lamps sit inside the grille. Its beam origins
        // project onto the fenders, about 120 pixels from the image centre.
        if (type.id == "volkswagen_golf_mk1_1983")
            for (int side : {0,1})
                require(horizontal[side] > 84*count[side] && horizontal[side] < 108*count[side],
                        "Golf headlamp glow left the grille");
    };
    bright(on);
    renderer.setRemoteHeadlightRange(0);
    renderer.render(camera);
    require(pixels()==off,"Turning off other headlights must hide both lenses and their beam");
    renderer.setRemoteHeadlightRange(60);
    renderer.setVehicleLighting(false);
    renderer.render(camera);
    bright(pixels());
    renderer.setSurfaceBuffer(true);
    renderer.render(camera);
    bright(pixels());
    renderer.setSurfaceBuffer(false);
    renderer.setVehicleLighting(true);
    renderer.setNight(false);
    renderer.setFlashlight(true);
}
void rearLights(viewer::Renderer& renderer,viewer::VehicleLayer& car,const std::filesystem::path& output) {
    renderer.setFlashlight(false); // Isolate lamp emission on the close, rear-facing surface.
    const auto& type = car.config(0);
    viewer::Camera camera;
    lookAt(camera,{0,1.3f,type.dimensions.z*.5f+3.1f},{0,1,0});
    const auto show = [&](bool brake, bool reverse) {
        auto pose = car.pose(0);
        pose.brakeLights = brake;
        pose.reverseLights = reverse;
        car.setPose(0,pose,{});
        renderer.render(camera);
        return pixels();
    };
    const auto off = show(false,false);
    const auto draws = renderer.vehicleStats().drawCalls;
    const auto red = show(true,false);
    renderer.setVehicleInstancing(false);
    equivalent(red,show(true,false));
    renderer.setVehicleInstancing(true);
    const auto white = show(false,true);
    require(renderer.vehicleStats().drawCalls==draws,"Rear lights split the body batch");
    const auto checkLenses = [](const auto& dark, const auto& brake, const auto& reverse) {
        std::array<int,2> stops{}, reversing{};
        for (std::size_t i=0; i<dark.size(); i+=4) {
            const auto side = (i/4)%960 < 480 ? 0 : 1;
            if (brake[i]>dark[i]+50 && brake[i]>brake[i+1]+90) ++stops[side];
            if (reverse[i+1]>dark[i+1]+50 && reverse[i+2]>dark[i+2]+50) ++reversing[side];
        }
        for (int side : {0,1})
            require(stops[side]>10 && reversing[side]>10,"Missing brake or reverse light on a fitted body");
    };
    checkLenses(off,red,white);
    renderer.setNight(true);
    const auto both = show(true,true);
    renderer.writeScreenshot(output/(type.id+"-lights.ppm"));
    renderer.setSurfaceBuffer(true);
    const auto compact = show(true,true);
    for (std::size_t i=0; i<off.size(); i+=4) {
        if ((red[i]>220 && red[i]>off[i]+90) || (white[i+1]>220 && white[i+1]>off[i+1]+90))
            require(both[i]>160 && std::abs(int(compact[i])-both[i])<15,
                    "Night lighting or surface storage lost lamp emission");
    }
    renderer.setSurfaceBuffer(false);
    // Isolate the lenses from light cast onto the bumper and the road.
    renderer.setVehicleLighting(false);
    const auto dark = show(false,false);
    const auto brake = show(true,false);
    checkLenses(dark,brake,show(false,true));
    renderer.setVehicleLighting(true);
    renderer.setNight(false);
    renderer.setFlashlight(true);
    show(false,false);
}
void drivingView(viewer::Renderer& renderer,viewer::VehicleLayer& cars) {
    using viewer::VehiclePart;
    const auto rest=cars.pose(0);
    const auto eye=rest.chassis.center+cars.config(0).seats.front().eyePosition;
    viewer::Camera camera;
    renderer.updateVehicles(cars,0);
    lookAt(camera,eye,eye+glm::vec3(0,0,-1));
    renderer.render(camera);
    const auto road=pixels();
    require(renderer.drivingSeat() && !cars.panels(0).changed(),"Invalid occupied cabin or glass state");
    cars.breakPane(0,VehiclePart::WindshieldLeft);
    cars.breakPane(0,VehiclePart::WindshieldRight);
    renderer.render(camera);
    equivalent(road,pixels());

    cars.setPose(0,rest,{});
    lookAt(camera,eye,eye+renderer.drivingSeat()->wheelCenter);
    renderer.render(camera);
    const auto straight=pixels();
    auto turn=rest;
    for (int i=0; i<2; ++i) {
        turn.wheels[i]=glm::rotate(glm::mat4(1),.5f,glm::vec3(0,1,0))*rest.wheels[i];
        turn.wheels[i][3]=rest.wheels[i][3];
    }
    cars.setPose(0,turn,{});
    renderer.render(camera);
    const auto left=pixels();
    int changed=0;
    for (int y=215; y<425; ++y) for (int x=375; x<585; ++x) {
        const auto i=4*(960*y+x);
        changed+=std::abs(int(left[i])-int(straight[i]))>8;
    }
    require(changed>600,"Steering did not rotate the visible spokes");
    renderer.setVehicleInstancing(false);
    renderer.render(camera);
    equivalent(left,pixels());
    renderer.setVehicleInstancing(true);
    cars.setPose(0,rest,{});
    renderer.render(camera);
    equivalent(straight,pixels());
    renderer.updateVehicles(cars);
}

void cockpitLighting(viewer::Renderer& renderer, viewer::VehicleConfig config) {
    // Put both pairs at the same spot near the eye to make illumination
    // of the wheel hub easy to distinguish from the dark cabin at night.
    const auto seat = config.seats.front().eyePosition;
    config.headlights = {seat - glm::vec3(.1f,0,0), seat + glm::vec3(.1f,0,0)};
    auto other = config;
    const glm::vec3 offset(6,0,0);
    for (auto& lamp : other.headlights) lamp -= offset;
    viewer::VehicleLayer cars(std::make_shared<viewer::PhysicsWorld>(), {config,other});
    const glm::vec3 center(0,.8f,0);
    cars.add(center);
    cars.add(center+offset,0,1);
    viewer::Camera camera;
    renderer.setNight(true);
    renderer.updateVehicles(cars,0);
    lookAt(camera,center+seat,center+seat+glm::vec3(0,0,-1));
    renderer.render(camera);
    require(renderer.drivingSeat() && renderer.vehicleStats().cockpitDepthTriangles>0,
            "The occupied cockpit must hide scenery before lighting");
    const auto forward = pixels();
    const auto eye = camera.position();
    lookAt(camera,eye,eye+renderer.drivingSeat()->wheelCenter);
    const auto hub = [&] {
        renderer.render(camera);
        return int(pixels()[4*(320*960+480)]);
    };
    renderer.setVehicleLighting(false);
    const auto dark = hub();
    renderer.setVehicleLighting(true);
    require(hub()==dark,"The car's own headlights lit the steering wheel");
    // A wall can push the third-person camera right up to a seat.
    renderer.updateVehicles(cars,0,{},true);
    require(hub()>dark+10 && !renderer.vehicleStats().cockpitDepthTriangles,
            "A close third-person camera inherited the cockpit lighting or depth pass");
    renderer.updateVehicles(cars,0,{1});
    const auto remote = hub();
    require(remote>dark+10,"The cockpit lost illumination from another car");
    auto pose = cars.pose(0);
    pose.damage.bits = 15; // Both front corners crushed. The other pair now occupies slot zero.
    cars.setPose(0,pose,{});
    require(hub()==remote,"Removing broken headlights also removed the remote pair");
    pose.damage.bits = 0;
    cars.setPose(0,pose,{});
    renderer.updateVehicles(cars,0);
    lookAt(camera,eye,eye+glm::vec3(0,0,-1));
    renderer.render(camera);
    equivalent(forward,pixels());
    const auto depthMode = renderer.sceneDepthMode();
    renderer.setSceneDepthMode(viewer::SceneDepthMode::Conventional24);
    renderer.render(camera);
    equivalent(forward,pixels());
    renderer.setSceneDepthMode(depthMode);

    // The daylight surface buffer resolves the world before the cockpit.
    // Neither the driver's glow nor stale depth should reach its hub.
    lookAt(camera,eye,eye+renderer.drivingSeat()->wheelCenter);
    renderer.setNight(false);
    renderer.setSurfaceBuffer(true);
    renderer.setVehicleLighting(false);
    const auto daylight = hub();
    renderer.setVehicleLighting(true);
    require(hub()==daylight && !renderer.vehicleStats().cockpitDepthTriangles,
            "The daylight surface buffer changed cockpit lighting or repeated its depth pass");
    renderer.setSurfaceBuffer(false);
    renderer.updateVehicles(cars);
}

void panels(viewer::Renderer& renderer,viewer::VehicleLayer& cars,const std::filesystem::path& output,
            const viewer::Model& scene) {
    using Part=viewer::VehiclePart;
    const auto rest=cars.pose(0);
    const auto& id=cars.config(0).id;
    viewer::Camera camera;
    if (id=="ural_4320") lookAt(camera,{-5,3,-4},{0,1.3f,-1.3f});
    else lookAt(camera,{-3.6f,2.1f,3.6f},{0,1,0});
    renderer.render(camera);
    const auto closed=pixels();
    cars.movePanel(0,Part::FrontLeft,210);
    cars.movePanel(0,Part::LeftGlass,165);
    cars.movePanel(0,Part::Trunk,200);
    cars.breakPane(0,Part::BackLeft);
    cars.breakPane(0,Part::WindshieldRight);
    renderer.render(camera);
    const auto open=pixels();
    std::size_t changed=0;
    for (std::size_t i=0;i<open.size();i+=4) changed+=std::abs(int(open[i])-int(closed[i]))>8;
    require(changed>600,"Opening a door left the rendered body unchanged");
    renderer.writeScreenshot(output/(id+"-open.ppm"));
    renderer.setVehicleInstancing(false);
    renderer.render(camera);
    equivalent(open,pixels());
    renderer.setVehicleInstancing(true);
    if (id=="toyota_corolla_1999") {
        std::vector<viewer::Model> levels(1);
        const auto cabin=viewer::prepareVehicleInterior(cars.config(0),levels,{1.05f});
        require(cabin && !cabin->cabin.indices.empty() && !cabin->wheel.indices.empty(),"Missing Corolla interior");
        const auto checkHalf=[&](float z,Part pane,const char* file) {
            cars.setPose(0,rest,{});
            lookAt(camera,{0,1.8f,z},{0,1.2f,0});
            renderer.render(camera);
            const auto full=pixels();
            const auto sealed=renderer.vehicleStats();
            cars.breakPane(0,pane);
            renderer.render(camera);
            // Removing a pane masks the same body draw. At this distance
            // the newly exposed cabin should add trim and one moving rim.
            const auto& exposed=renderer.vehicleStats();
            require(exposed.drawCalls==sealed.drawCalls+2 &&
                    exposed.triangles==sealed.triangles+(cabin->cabin.indices.size()+cabin->wheel.indices.size())/3,
                    "Missing or duplicated cabin behind broken glass");
            const auto half=pixels();
            renderer.writeScreenshot(output/file);
            // Both selected panes are on screen left in their respective views.
            int left=0,right=0;
            for (std::size_t i=0;i<full.size();i+=4) {
                if (std::abs(int(half[i])-int(full[i]))<8) continue;
                const int x=(i/4)%960;
                if (x<477) ++left;
                if (x>483) ++right;
            }
            require(left>600 && right<50,"A broken pane must affect just its half of the glass");
            return half;
        };
        checkHalf(4.5f,Part::BackLeft,"rear-window.ppm");
        const auto half=checkHalf(-3.6f,Part::WindshieldRight,"windscreen.ppm");
        renderer.setSurfaceBuffer(true);
        renderer.render(camera);
        const auto shaded=pixels();
        double error=0;
        for (std::size_t i=0;i<half.size();++i) error+=std::abs(int(half[i])-int(shaded[i]));
        require(error/half.size()<1.0,"Surface lighting lost the panel cutouts");
        renderer.setSurfaceBuffer(false);
        renderer.setSkipHighestDetail(true);
        checkHalf(4.5f,Part::BackLeft,"rear-window-lod1.ppm");
        renderer.setSkipHighestDetail(false);
        renderer.setCosmeticDetail(viewer::CosmeticDetail::Off,scene);
        checkHalf(-3.6f,Part::WindshieldRight,"windscreen-off.ppm");
        renderer.setCosmeticDetail(viewer::CosmeticDetail::Full,scene);
        cars.setPose(0,rest,{});
        drivingView(renderer,cars);
        lookAt(camera,{-3.6f,2.1f,3.6f},{0,1,0});
    }
    cars.setPose(0,rest,{});
    renderer.render(camera);
    equivalent(closed,pixels());
}
void run(const std::filesystem::path& models,const std::filesystem::path& configs,const std::filesystem::path& output) {
    std::filesystem::create_directories(output);
    viewer::Model scene; scene.materials.push_back({});
    interior_fixture::quad(scene,{-400,0,-400},{-400,0,400},{400,0,400},{400,0,-400},"terrain");
    interior_fixture::bounds(scene);
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::CollisionWorld ground(scene);
    viewer::Renderer renderer(scene,VIEWER_SHADER_DIR);
    renderer.resize(960,640); renderer.setHaze(false); renderer.setGroundFog(false); renderer.setShadows(false);
    renderer.setVehicleAssets(models,&ground);
    const auto types=viewer::loadVehicleConfigs(configs);
    {
        viewer::Camera camera;
        lookAt(camera,{0,3,-25},{0,1,-50});
        renderer.render(camera);
        const auto emptyStreet=pixels();
        viewer::VehicleLayer behind(physics,types);
        // Face away so the offscreen car cannot shine its lights into view.
        behind.add({0,.8f,0},glm::radians(180.f));
        renderer.updateVehicles(behind);
        renderer.render(camera);
        const auto& stats=renderer.vehicleStats();
        require(stats.boundsUpdated==1 && stats.drawCalls==0 && stats.triangles==0,
                "Loading an offscreen car must only count its new bounds");
        require(pixels()==emptyStreet,"First vehicle upload changed the street behind the camera");
    }
    {
        viewer::VehicleLayer cars(physics,{types.front()});
        cars.add({0,viewer::vehiclePivotHeight,0});
        cars.add({200,viewer::vehiclePivotHeight,0});
        viewer::Camera camera;
        lookAt(camera,{5,2,-4},{0,1,0});
        renderer.updateVehicles(cars);
        renderer.render(camera);
        const auto original = pixels();
        const auto draws = renderer.vehicleStats().drawCalls;
        // Loading draws into a small target with both shader sets. The first
        // presented frame must use the requested settings and the same car.
        {
            viewer::Renderer loaded(scene, VIEWER_SHADER_DIR);
            loaded.setVehicleAssets(models,&ground);
            loaded.setHaze(false);
            loaded.setGroundFog(false);
            viewer::GraphicsSettings startup;
            startup.distantScenery = viewer::distantSceneryDisabledIndex;
            startup.shadowCasters = viewer::ShadowCasters::None;
            startup.cosmeticDetail = viewer::CosmeticDetail::Off;
            viewer::initializeRendererSettings(loaded, scene, startup, camera, cars);
            loaded.resize(960,640);
            loaded.render(camera);
            require(loaded.cosmeticDetail() == viewer::CosmeticDetail::Off && loaded.vehicleStats().drawCalls == draws,
                    "Startup did not leave the car in the selected Off mode");
            loaded.setCosmeticDetail(viewer::CosmeticDetail::Full,scene);
            loaded.render(camera);
            equivalent(original,pixels());
        }
        move(cars,0,{200,0,0}); move(cars,1,{-200,0,0});
        renderer.render(camera);
        const auto painted = pixels();
        std::size_t changed=0;
        for (std::size_t i=0; i<painted.size(); i+=4)
            changed += std::abs(int(painted[i])-int(original[i]))>12;
        require(changed>1000 && renderer.vehicleStats().drawCalls==draws,
                "A second car at the same pose must change paint without extra draws");
        move(cars,1,{200,0,0}); renderer.render(camera);
        move(cars,1,{-200,0,0}); renderer.render(camera); equivalent(painted,pixels());
        renderer.setVehicleInstancing(false); renderer.render(camera); equivalent(painted,pixels());
        renderer.setVehicleInstancing(true);
        for (auto detail : {viewer::CosmeticDetail::Off, viewer::CosmeticDetail::Low}) {
            renderer.setCosmeticDetail(detail,scene);
            renderer.render(camera);
            const auto finish = pixels();
            require(finish != painted, "Reducing cosmetics had no effect on the car");
            move(cars,0,{-200,0,0}); move(cars,1,{200,0,0});
            renderer.render(camera);
            const auto other = pixels();
            std::size_t repainted = 0;
            for (std::size_t i=0; i<finish.size(); i+=4)
                repainted += std::abs(int(finish[i])-int(other[i]))>12;
            require(repainted>1000 && renderer.vehicleStats().drawCalls==draws,
                    "Reducing cosmetic detail removed the paint palette or split the batch");
            move(cars,0,{200,0,0}); move(cars,1,{-200,0,0});
        }
        renderer.setCosmeticDetail(viewer::CosmeticDetail::Full,scene);
        renderer.render(camera);
        equivalent(painted,pixels());
    }
    VehicleTextures textures;
    for(const auto& type:types) {
        const auto detailedWheels=validateAssets(models,type,&textures);
        viewer::VehicleLayer car(physics,{type}); car.add({0,.8f,0});
        renderer.setVehicleInstancing(false);
        renderer.updateVehicles(car);
        viewer::Camera camera;
        lookAt(camera,{0,2,-40},{0,1,0}); renderer.render(camera);
        require(renderer.vehicleTextureCount()==textures.count(),
                "Vehicle LoDs must share only identical painted textures and sampling settings");
        require(renderer.vehicleStats().wheelUploads==0 && renderer.vehicleStats().roundedWheelCars==0 &&
                renderer.vehicleStats().contactPatches==0,
                "Distant cars generated detailed tires");
        lookAt(camera,{5,3,-6},{0,1,0}); renderer.render(camera);
        require(renderer.vehicleStats().wheelUploads==std::size_t(detailedWheels),
                "Wheel mesh must upload on the first close draw");
        const auto reference=pixels();
        renderer.setVehicleInstancing(true);renderer.render(camera);
        equivalent(reference,pixels());
        require(renderer.vehicleStats().boundsUpdated==0,"Unchanged car unnecessarily refitted its bounds");
        const auto near=renderer.vehicleStats();
        require(near.contactPatches==(type.id=="ural_4320" ? 7u : 5u),"Wrong number of ground contacts");
        require(near.cabReflections==(type.id=="ural_4320" ? 3u : 0u),"Unexpected exterior cab reflection");
        if (type.id=="ural_4320") {
            renderer.setCosmeticDetail(viewer::CosmeticDetail::Low,scene);
            renderer.render(camera);
            require(!renderer.vehicleStats().cabReflections && renderer.vehicleStats().contactPatches==near.contactPatches,
                    "Low must remove the cab glints while keeping the truck grounded");
            renderer.setCosmeticDetail(viewer::CosmeticDetail::Full,scene);
        }
        require(near.levels[0]==1 && near.drawCalls>0,"Near car did not draw LOD0");
        require(near.roundedWheelCars==std::size_t(detailedWheels) && near.wheelUploads==0,
                "Instancing dropped or re-uploaded close wheels");
        renderer.setSurfaceBuffer(true);
        renderer.render(camera);
        const auto& compact=renderer.vehicleStats();
        require(renderer.sceneStats().surfaces.vehicleDraws+near.transparentDrawCalls+1==near.drawCalls &&
                compact.transparentDrawCalls==near.transparentDrawCalls && compact.triangles==near.triangles,
                "The surface pass dropped or duplicated an opaque or glass vehicle draw");
        const auto shaded=pixels();
        double error=0;
        for(std::size_t i=0;i<reference.size();++i) error+=std::abs(int(shaded[i])-int(reference[i]));
        require(error/reference.size()<1.0,"Excessive vehicle color error after surface lighting and glass");
        renderer.setSurfaceBuffer(false);
        renderer.setSkipHighestDetail(true); renderer.render(camera);
        require(renderer.vehicleStats().levels[0]==0 && renderer.vehicleStats().levels[1]==1 &&
                renderer.vehicleStats().roundedWheelCars==0,
                "Highest-detail restriction must use LOD1 for close cars");
        renderer.setSkipHighestDetail(false); renderer.render(camera);
        require(renderer.vehicleStats().levels[0]==1,"Disabling the restriction must restore car LOD0");
        renderer.writeScreenshot(output/(type.id+".ppm"));
        panels(renderer,car,output,scene);
        frontLights(renderer,car,output);
        rearLights(renderer,car,output);
        const auto rest = car.pose(0);
        lookAt(camera,{-3,2,-4},{0,.8f,0});
        renderer.render(camera,1);
        const auto intact=pixels();
        const auto before=renderer.vehicleStats();
        car.damageAt(0,{-.4f*type.dimensions.x,0,-.5f*type.dimensions.z},17);
        renderer.render(camera,1);
        const auto dented=pixels();
        const auto after=renderer.vehicleStats();
        require(after.drawCalls==before.drawCalls && after.smokePuffs==9 && after.triangles==before.triangles+18 &&
                after.contactPatches==before.contactPatches,"Damage split the vehicle batch or dropped contacts");
        std::size_t changed=0;
        for(std::size_t i=0;i<dented.size();i+=4) changed+=std::abs(int(intact[i])-int(dented[i]))>12;
        require(changed>600,"Damage had no visible effect");
        renderer.setCosmeticDetail(viewer::CosmeticDetail::Off,scene);
        renderer.render(camera,1);
        require(renderer.vehicleStats().smokePuffs==9 && renderer.vehicleStats().contactPatches==before.contactPatches,
                "Cosmetic settings hid engine damage or tyre contacts");
        renderer.setCosmeticDetail(viewer::CosmeticDetail::Full,scene);
        // A distant light selects the general program without lighting this car.
        // Match the daylight path, including wheel cutouts and sorted glass.
        renderer.setExplosionLights({{{0,500,0},{1,1,1},1.f}});
        renderer.render(camera,1);
        equivalent(dented,pixels());
        renderer.setExplosionLights({});
        renderer.setVehicleInstancing(false); renderer.render(camera,1); equivalent(dented,pixels());
        renderer.setVehicleInstancing(true);
        renderer.setSurfaceBuffer(true); renderer.render(camera,1);
        const auto packedDamage=pixels();
        double damageError=0;
        for (std::size_t i=0;i<dented.size();++i) damageError+=std::abs(int(dented[i])-int(packedDamage[i]));
        require(damageError/dented.size()<1.0,"Surface lighting lost the damage state");
        renderer.setSurfaceBuffer(false);
        car.setPose(0,rest,{});
        renderer.render(camera,1);
        equivalent(intact,pixels());
        require(!renderer.vehicleStats().smokePuffs,"Repair left stale engine smoke");
        auto raised = rest;
        raised.wheels[0][3].y += .5f;
        car.setPose(0,raised,{});
        renderer.render(camera);
        require(renderer.vehicleStats().contactPatches+1==near.contactPatches,
                "Lifting a front wheel must remove only its own contact");
        car.setPose(0,rest,{});
        move(car,0,{0,1,0});
        renderer.render(camera);
        require(renderer.vehicleStats().contactPatches==0,"Airborne car retained contact shadows");
        move(car,0,{0,-1,0});
        if (type.id == "japanese_kei_truck_1990s" || type.id == "ural_4320") {
            const auto eye = car.pose(0).chassis.center + type.seats[0].eyePosition;
            lookAt(camera,eye,eye+glm::vec3(0,0,-10));
            renderer.updateVehicles(car,0); renderer.render(camera);
            require(renderer.vehicleStats().cabReflections==0,"Exterior reflection visible from the driver's seat");
            renderer.writeScreenshot(output/(type.id=="ural_4320" ? "ural-4320-driver.ppm" : "kei-truck-driver.ppm"));
            renderer.updateVehicles(car);
        }
        if (type.id == "ural_4320") {
            lookAt(camera,{-6,3.5f,8},{0,1.3f,0}); renderer.render(camera);
            renderer.writeScreenshot(output/"ural-4320-rear.ppm");
        }
        const float distances[]{30,70,140};
        for(std::size_t level=1;level<4;++level) {
            lookAt(camera,{0,2,-distances[level-1]},{0,1,0}); renderer.render(camera);
            const auto stats=renderer.vehicleStats();
            require(stats.levels[level]==1 && stats.triangles<=near.triangles,"Distance failed to select reduced geometry");
        }
        camera.cycleViewMode(); camera.cycleViewMode();
        renderer.render(camera);
        require(renderer.vehicleStats().levels[0]==1,"Scope failed to restore full mesh");
        require(renderer.vehicleStats().roundedWheelCars==0 && renderer.vehicleStats().residentWheelSets==0,
                "Zoom at a distance must not retain or generate close wheels");
        lookAt(camera,{0,2,-350},{0,1,0});
        // New camera at normal FOV, to test distance removal.
        viewer::Camera far; lookAt(far,{0,2,-350},{0,1,0}); renderer.render(far);
        require(renderer.vehicleStats().distanceCulled==1 && renderer.vehicleStats().drawCalls==0,"Distant car was not culled");
        renderer.setVehicleDistanceDetail(false); renderer.render(far);
        require(renderer.vehicleStats().levels[0]==1,"Disabled detail did not retain full car");
        require(renderer.vehicleStats().wheelUploads==0 && renderer.vehicleStats().roundedWheelCars==0,
                "Forced LOD0 loaded close wheels at a distance");
        renderer.setVehicleDistanceDetail(true);
        renderer.updateVehicles(car,0); renderer.render(far);
        require(renderer.vehicleStats().levels[0]==1 && !renderer.vehicleStats().cockpitDepthTriangles,
                "Exterior view of an occupied car lost near detail or drew cockpit depth");
        renderer.updateVehicles(car);
        viewer::Camera shadowCamera; lookAt(shadowCamera,{5,3,-6},{0,1,0});
        renderer.setShadows(true); renderer.setNight(true); renderer.setFlashlightShadows(true); renderer.render(shadowCamera);
        const auto shadowed=pixels();
        renderer.setVehicleInstancing(false);renderer.render(shadowCamera);equivalent(shadowed,pixels());
        renderer.setVehicleInstancing(true);
        renderer.setNight(false); renderer.setShadows(false);
        GLboolean depth=GL_FALSE; glGetBooleanv(GL_DEPTH_WRITEMASK,&depth);
        require(depth==GL_TRUE && glIsEnabled(GL_BLEND)==GL_FALSE,"Vehicle material draws leaked GL state");
        viewer::Renderer::checkErrors("vehicle LoD material and shadow passes");
        if (detailedWheels && type.id=="toyota_corolla_1999") {
            // Same type and level, two instances sharing the close wheels
            // and one physically distant instance retaining its original set.
            car.add({-3,.8f,0});
            car.add({6,.8f,-28});
            auto pose = car.pose(0);
            pose.brakeLights = true;
            car.setPose(0,pose,{});
            pose = car.pose(1);
            pose.reverseLights = true;
            pose.damage.bits = 0xc800;
            car.setPose(1,pose,{});
            renderer.setVehicleDistanceDetail(false);
            viewer::Camera street;
            lookAt(street,{0,2,10},{0,1,0});
            renderer.render(street);
            const auto stats = renderer.vehicleStats();
            require(stats.levels[0]==3,"The mixed-distance check must see all three cars");
            require(stats.roundedWheelCars==2 && stats.residentWheelSets==1 && stats.wheelUploads==0,
                    "Close and distant instances did not share the correct wheel sets");
            const auto batched = pixels();
            renderer.setVehicleInstancing(false);
            renderer.render(street);
            equivalent(batched,pixels());
            for (const auto& [distance,count] : std::array<std::pair<float,std::size_t>,4>{
                    {{20.f,2},{23.f,0},{20.f,0},{17.f,2}}}) {
                lookAt(street,{0,2,distance},{0,1,0});
                renderer.render(street);
                require(renderer.vehicleStats().roundedWheelCars==count,"Physical wheel range lost hysteresis");
            }
            renderer.setVehicleInstancing(true);
            renderer.setVehicleDistanceDetail(true);
        }
        if (type.id=="volkswagen_golf_mk1_1983") cockpitLighting(renderer,type);
        viewer::VehicleLayer rolling(physics,{type});
        rolling.add({0,.8f,0});
        renderer.updateVehicles(rolling);
        rollingChecks(renderer,rolling,output,detailedWheels);
        viewer::Renderer::checkErrors("rolling wheels");
    }
    const auto uniqueTextures = textures.count();
    require(uniqueTextures>0 && uniqueTextures<textures.slots,"Expected duplicate vehicle textures");
    std::cout<<textures.slots<<" vehicle texture slots use "<<uniqueTextures<<" distinct textures including "
             <<textures.finishes.size()<<" finish masks\n";
    textures.unique.clear();
    // Repeated types reuse uploaded geometry/textures. Isolated diagnostics time
    // complete render calls with a blocking query, never production render timing.
    viewer::VehicleLayer fleet(physics,types);
    for(int z=0;z<12;++z) for(int x=0;x<16;++x) fleet.add({(x-7.5f)*4.5f,.8f,-float(z)*6},0,(x+z)%types.size());
    renderer.updateVehicles(fleet);
    viewer::Camera camera; lookAt(camera,{0,20,35},{0,0,-30});
    std::ofstream report(output/"timing.csv");
    report<<"gpu,mode,round,gpu_ms,wall_ms,triangles,draw_calls,instanced_draws,transparent_draws,visibility_tests\n";
    std::cout<<"OpenGL renderer: "<<glGetString(GL_RENDERER)<<'\n';
    for(int round=0;round<4;++round) for(int mode=0;mode<3;++mode) {
        renderer.setVehicleDistanceDetail(mode!=0);renderer.setVehicleInstancing(mode==2);
        for(int warm=0;warm<6;++warm) renderer.render(camera);
        glFinish(); GLuint query; glGenQueries(1,&query);
        const auto start=std::chrono::steady_clock::now();
        glBeginQuery(GL_TIME_ELAPSED,query);
        for(int frame=0;frame<20;++frame) renderer.render(camera);
        glEndQuery(GL_TIME_ELAPSED); glFinish();
        const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/20;
        GLuint64 ns=0; glGetQueryObjectui64v(query,GL_QUERY_RESULT,&ns); glDeleteQueries(1,&query);
        report<<'"'<<glGetString(GL_RENDERER)<<"\","<<(mode==0?"near_individual":mode==1?"lod_individual":"lod_instanced")<<','<<round<<','<<double(ns)/20000000<<','<<elapsed<<','<<renderer.vehicleStats().triangles<<','<<renderer.vehicleStats().drawCalls<<','<<renderer.vehicleStats().instancedDrawCalls<<','<<renderer.vehicleStats().transparentDrawCalls<<','<<renderer.vehicleStats().testedInstances<<'\n';
    }
    renderer.setVehicleDistanceDetail(true);renderer.setVehicleInstancing(false);renderer.render(camera);
    const auto individual=renderer.vehicleStats();const auto reference=pixels();
    renderer.setVehicleInstancing(true);renderer.render(camera);equivalent(reference,pixels());
    require(renderer.vehicleStats().triangles==individual.triangles && renderer.vehicleStats().drawCalls<individual.drawCalls/2,
            "Instancing did not reduce fleet submissions while preserving geometry");
    renderer.writeScreenshot(output/"fleet.ppm");
    renderer.setVehicleAssets(models,&ground);
    require(renderer.vehicleTextureCount()==0,"Replacing the vehicle catalog retained old textures");
    renderer.render(camera);
    require(renderer.vehicleTextureCount()==uniqueTextures,"Reloading the fleet lost texture sharing");
    equivalent(reference,pixels());
    viewer::VehicleLayer scattered(physics,{types[0]});
    for(int i=0;i<1000;++i) scattered.add({1000.f+float(i%40)*20,.8f,-float(i/40)*20});
    renderer.updateVehicles(scattered);
    viewer::Camera close;lookAt(close,{5,3,6},{0,1,0});renderer.render(close);
    require(renderer.vehicleStats().drawCalls==0 && renderer.vehicleStats().testedInstances<100,
            "Spatial index scanned/drew the distant population");
    move(scattered,800,glm::vec3(0,.8f,0)-scattered.pose(800).chassis.center);
    renderer.render(close); // Explicit poses must invalidate the cache without updateVehicles.
    require(renderer.vehicleStats().levels[0]==1 && renderer.vehicleStats().boundsUpdated==1,
            "Moving a previously culled car failed to refit its visibility bounds");
    std::cout<<"1000-car indexed query: "<<renderer.vehicleStats().rangeCandidates<<" range candidates, "
             <<renderer.vehicleStats().testedNodes<<" nodes, "<<renderer.vehicleStats().testedInstances<<" individual bounds tested\n";
    renderer.render(close);require(renderer.vehicleStats().boundsUpdated==0,"Stationary population refitted every frame");
    scattered.setDriven(800,true);
    const auto revision=scattered.poseRevision(800);
    physics->step(1.f/60);
    require(scattered.poseRevision(800)!=revision,"Physics motion did not invalidate vehicle pose cache");
    renderer.render(close);require(renderer.vehicleStats().boundsUpdated>0,"Simulated movement left stale render bounds");
    move(scattered,800,{1000,0,0});renderer.render(close);
    require(renderer.vehicleStats().drawCalls==0,"A car moved away but remained visible in the spatial index");
    const auto truck = std::find_if(types.begin(),types.end(),[](const auto& type) { return type.id=="japanese_kei_truck_1990s"; });
    if (truck != types.end()) {
        viewer::VehicleLayer comparison(physics,types);
        comparison.add({-2.1f,viewer::vehiclePivotHeight,0},0,0);
        comparison.add({2.1f,viewer::vehiclePivotHeight,0},0,std::size_t(truck-types.begin()));
        renderer.updateVehicles(comparison);
        lookAt(camera,{6,3,-8},{0,.8f,0}); renderer.render(camera);
        renderer.writeScreenshot(output/"kei-truck-scale.ppm");
    }
    const auto ural = std::find_if(types.begin(),types.end(),[](const auto& type) { return type.id=="ural_4320"; });
    if (ural != types.end()) {
        viewer::VehicleLayer comparison(physics,types);
        comparison.add({-2.5f,viewer::vehiclePivotHeight,0},0,0);
        comparison.add({2.5f,viewer::vehiclePivotHeight,0},0,std::size_t(ural-types.begin()));
        renderer.updateVehicles(comparison);
        lookAt(camera,{10,5,-13},{0,1.2f,0}); renderer.render(camera);
        renderer.writeScreenshot(output/"ural-4320-scale.ppm");
    }
    viewer::Renderer::checkErrors("vehicle fleet");
}
}
int main(int argc,char** argv) {
    if(argc!=4 && argc!=5) return 1;
    if(!std::filesystem::exists(std::filesystem::path(argv[1])/"lods.json")) return 77;
    if (argc==5) {
        if (std::string(argv[4])!="--cpu-only") return 1;
        try {
            const auto types = viewer::loadVehicleConfigs(argv[2]);
            for (const auto& type : types)
                validateAssets(argv[1],type);
            std::cout<<"All "<<types.size()<<" vehicle types and "<<types.size()*4<<" LoDs match their configured fitting frames\n";
            return 0;
        } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
    }
    if(!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE); glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window=glfwCreateWindow(960,640,"Vehicle LoDs",nullptr,nullptr);
    if(!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); viewer::initializeOpenGL();
    int result=0;
    try {run(argv[1],argv[2],argv[3]);} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';result=1;}
    glfwDestroyWindow(window); glfwTerminate(); return result;
}
