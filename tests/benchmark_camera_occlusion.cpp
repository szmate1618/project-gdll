#include "renderer.hpp"
#include "camera_occlusion.hpp"
#include "visibility_graph_trial.hpp"
#include "floorplan_layer.hpp"
#include "door_layer.hpp"
#include "pole_layer.hpp"
#include "guardrail_layer.hpp"
#include "model_merge.hpp"
#include "physics_world.hpp"
#include "physics_scene.hpp"
#include "interior_objects.hpp"
#include "ground_items.hpp"
#include "box_layer.hpp"
#include "house_polygon.hpp"

#include <GLFW/glfw3.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string_view>

namespace {
using namespace viewer;
using Clock=std::chrono::steady_clock;
constexpr int width=1280,height=720,warmup=24;
const char* names[]={"off","general","indoor"};
struct View {
    std::string name;
    Camera camera;
    bool moving=false;
    float forwardTravel=0;
    std::optional<std::size_t> interiorDoor{};
    float doorAngle=1.45f;
};
Camera aim(glm::vec3 eye,glm::vec3 target) { Camera c; c.setPosition(eye); return c.aimed(target-eye); }
View outdoor(std::string name,glm::vec3 eye,float yaw,float pitch,bool moving=false) {
    Camera c; c.setPosition(eye); c.setOrientation(yaw,pitch); return {std::move(name),c,moving};
}
glm::vec2 center(const HouseRoom& room) {
    glm::vec2 c(0); for (auto p:room.polygon) c+=p; return c/float(room.polygon.size());
}
void roomView(std::vector<View>& views,const HouseFloorplan& plan,const HouseRoom& room,std::string name) {
    const auto mid=center(room);
    for (std::size_t i=0;i<room.polygon.size();++i) {
        const auto edge=(room.polygon[i]+room.polygon[(i+1)%room.polygon.size()])*.5f;
        if (glm::distance(edge,mid)<.6f) continue;
        const auto eye=edge+glm::normalize(mid-edge)*.75f;
        if (!house_polygon::contains(room.polygon,eye)) continue;
        const float y=plan.roomFloor(room)+1.55f;
        views.push_back({name,aim({eye.x,y,eye.y},{edge.x,y,edge.y}),true});
        return;
    }
    throw std::runtime_error("Cannot place room camera "+name);
}
// Use a real sight line that crosses an interior doorway before an exterior
// window. Both openings must remain visible when the player turns in place.
bool crossesOpaqueMesh(const Model& m,const DrawInstance& draw,glm::vec3 start,glm::vec3 end) {
    const auto flight=glm::dvec3(end-start);
    const auto& mesh=m.primitives[draw.primitive];
    for (std::size_t i=0;i+2<mesh.indices.size();i+=3) {
        std::array<glm::dvec3,3> t;
        for (int j=0;j<3;++j) t[j]=glm::vec3(draw.transform*glm::vec4(mesh.vertices[mesh.indices[i+j]].position,1));
        const auto edge=t[1]-t[0],other=t[2]-t[0],h=glm::cross(flight,other);
        const double determinant=glm::dot(edge,h);
        if (std::abs(determinant)<1e-8) continue;
        const auto offset=glm::dvec3(start)-t[0],q=glm::cross(offset,edge);
        const double u=glm::dot(offset,h)/determinant,v=glm::dot(flight,q)/determinant;
        const double along=glm::dot(other,q)/determinant;
        if (u>=0 && v>=0 && u+v<=1 && along>0 && along<1) return true;
    }
    return false;
}
void doorToWindow(std::vector<View>& views,const Model& scene,const HouseFloorplan& plan,const char* routeName) {
    const auto drawOf=[&](const char* suffix)->const DrawInstance& {
        const auto found=std::find_if(scene.draws.begin(),scene.draws.end(),[&](const auto& d){return d.name==plan.name+suffix;});
        if (found==scene.draws.end()) throw std::runtime_error("Missing facade for doorway fixture");
        return *found;
    };
    const auto& windows=drawOf("_windows");
    const auto& wall=drawOf("_detailed_walls");
    const auto& mesh=scene.primitives[windows.primitive];
    for (const auto& door:plan.doors) {
        if (door.entrance) continue;
        for (std::size_t i=0;i+2<mesh.indices.size();i+=3) {
            glm::vec3 target(0);
            for(int j=0;j<3;++j)
                target+=glm::vec3(windows.transform*glm::vec4(mesh.vertices[mesh.indices[i+j]].position,1))/3.f;
            if (target.y>plan.floor+3 || target.y<plan.floor+.7f) continue;
            const glm::vec3 gate{door.panel.center.x,target.y,door.panel.center.z};
            if (std::abs(gate.y-door.panel.center.y)>door.panel.halfExtents.y-.08f || glm::distance(target,gate)<1.5f) continue;
            const auto ray=glm::normalize(target-gate);
            if (std::abs(glm::dot(ray,door.panel.outward))<.45f) continue;
            const auto eye=gate-1.1f*ray,end=target+.25f*ray;
            if (!plan.containsInterior(eye) || plan.containsInterior(end) || crossesOpaqueMesh(scene,wall,eye,end)) continue;
            if (std::any_of(plan.structure.draws.begin(),plan.structure.draws.end(),[&](const auto& d){
                return crossesOpaqueMesh(plan.structure,d,eye,end);
            })) continue;
            views.push_back({routeName,aim(eye,target),true,0,door.id});
            return;
        }
    }
    throw std::runtime_error("No unobstructed route through the interior door and exterior window");
}
std::vector<View> cameras(const Model& scene,const FloorplanLayer& floors,const std::vector<DoorPanel>& panels,
                          std::vector<std::size_t>& openDoors,bool graphs) {
    std::vector<View> v{
        outdoor("town",{-526.465f,.127522f,296.095f},-90,0,true),
        outdoor("large-facade",{-656.325f,3.13896f,229.86f},-90,0,true),
        outdoor("large-building",{-1967.99f,18.1946f,-1585.78f},-90,0,true),
        outdoor("clearing",{2991.82f,39.254f,-507.753f},-135,1.1f,true),
        outdoor("old-forest",{2249.35f,36.5938f,-1250.22f},180,0),
        outdoor("aerial",{2249.35f,241.585f,-1250.22f},0,-89)};
    auto walk=v.front();
    walk.name="street-walk";
    walk.forwardTravel=12.f;
    v.push_back(walk);
    if (graphs) {
        auto crossing=walk;
        crossing.name="street-boundary";
        crossing.forwardTravel=24.f;
        v.push_back(crossing);
    }
    const auto& shop=floors.resident().at("building_way_1339109106_0");
    if (graphs) doorToWindow(v,scene,shop,"shop-door-to-window");
    const auto& flat=floors.resident().at("building_way_183872195_0");
    for (const auto& room:shop.rooms) {
        if (room.purpose==HouseRoom::Purpose::Stockroom) roomView(v,shop,room,"shop-stockroom");
        if (room.purpose==HouseRoom::Purpose::SalesFloor) roomView(v,shop,room,"shop-sales");
    }
    bool partition=false;
    for (const auto& draw:shop.structure.draws) {
        const auto& mesh=shop.structure.primitives[draw.primitive];
        for(std::size_t i=0;i+5<mesh.indices.size() && !partition;i+=3) {
            if(mesh.indices[i]!=mesh.indices[i+3] || mesh.indices[i+2]!=mesh.indices[i+4]) continue;
            const auto vertex=[&](int j) { return glm::vec3(draw.transform*glm::vec4(mesh.vertices[mesh.indices[i+j]].position,1)); };
            const auto a=vertex(0),b=vertex(1),c=vertex(2),d=vertex(5);
            const auto n=glm::normalize(glm::cross(b-a,c-a));
            if(std::abs(n.y)>.05f || glm::distance(a,b)<1.8f || std::abs(c.y-a.y)<2.f) continue;
            auto target=(a+b+c+d)*.25f; target.y=shop.floor+1.55f;
            auto eye=target+n*.7f;
            if(!shop.containsInterior(eye)) eye=target-n*.7f;
            if(shop.containsInterior(eye)) { v.push_back({"shop-solid-partition",aim(eye,target),true}); partition=true; }
        }
        if(partition) break;
    }
    if(!partition) throw std::runtime_error("Missing solid indoor wall control");
    const auto upper=std::find_if(flat.rooms.begin(),flat.rooms.end(),[](const auto& r) {
        return r.storey==1 && r.apartment.has_value();
    });
    if (upper==flat.rooms.end()) throw std::runtime_error("No upper apartment");
    roomView(v,flat,*upper,"apartment-wall");
    const auto& stair=flat.stairs.at(0);
    const auto direction=glm::normalize(stair.top-stair.bottom);
    auto eye=stair.top+direction*.4f+glm::vec3(0,1.5f,0);
    v.push_back({"apartment-stair",aim(eye,stair.bottom),true});
    for (std::size_t id=0;id<panels.size();++id) {
        const auto& p=panels[id];
        if (scene.draws[p.draw].name.rfind(shop.name+"_",0)!=0) continue;
        openDoors.push_back(id);
        if (openDoors.size()==1) {
            eye=p.center-p.outward*1.5f; eye.y=shop.floor+1.55f;
            if (!shop.containsInterior(eye)) throw std::runtime_error("Shop entrance camera must start inside");
            v.push_back({"shop-door",aim(eye,eye+p.outward),true});
            v.push_back({"shop-threshold",aim(eye,eye+p.outward),true,3.f});
            v.push_back({"shop-exterior",aim(eye+p.outward*3.f,eye),true});
        }
    }
    if (openDoors.empty()) throw std::runtime_error("Shop requires exterior door");
    for (const auto& d:shop.doors) if(d.entrance) openDoors.push_back(d.id);
    for (const auto& d:scene.draws) {
        if (d.name!=shop.name+"_windows") continue;
        const auto& m=scene.primitives[d.primitive];
        for (std::size_t i=0;i+2<m.indices.size();i+=3) {
            std::array<glm::vec3,3> t;
            for(int j=0;j<3;++j) t[j]=glm::vec3(d.transform*glm::vec4(m.vertices[m.indices[i+j]].position,1));
            const auto target=(t[0]+t[1]+t[2])/3.f;
            auto n=glm::normalize(glm::cross(t[1]-t[0],t[2]-t[0]));
            if (target.y>shop.floor+3 || std::abs(n.y)>.1f) continue;
            eye=target-n*1.4f;
            if (!shop.containsInterior(eye)) eye=target+n*1.4f;
            if (shop.containsInterior(eye)) { auto window=aim(eye,target);
                v.push_back({"shop-window",window,true});
                if (graphs) {
                    window.setOrientation(window.yawDegrees()+32,window.pitchDegrees());
                    v.push_back({"shop-oblique",window,true});
                }
                return v; }
        }
    }
    throw std::runtime_error("Shop requires a visible ground-floor window");
}
Camera pose(const View& v,int step,int frames) {
    auto c=v.camera;
    if (!v.moving) return c;
    const float phase=float(step)/frames;
    const auto forward=c.direction(),side=glm::normalize(glm::cross(forward,glm::vec3(0,1,0)));
    const float wave=std::sin(phase*6.2831853f);
    c.setPosition(c.position()+side*(.12f*wave)+forward*(std::clamp(phase,0.f,1.f)*v.forwardTravel));
    c.setOrientation(c.yawDegrees()+12.f*wave,c.pitchDegrees()+2.f*wave);
    return c;
}
struct Image { std::vector<unsigned char> rgb; std::vector<float> depth; };
Image readImage() {
    Image i; i.rgb.resize(width*height*3); i.depth.resize(width*height);
    glReadBuffer(GL_COLOR_ATTACHMENT0); glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,i.rgb.data());
    glReadPixels(0,0,width,height,GL_DEPTH_COMPONENT,GL_FLOAT,i.depth.data()); return i;
}
}
int main(int argc,char** argv) {
    const bool fullViewOnly = argc == 10 && std::string_view(argv[9]) == "--full-view-only";
    const bool exportGraph=argc==10 && std::string_view(argv[9])=="--export-visibility";
    const bool connected=argc==10 && std::string_view(argv[9])=="--connected-portals";
    const bool graphTrial=argc==11 && std::string_view(argv[9])=="--visibility-graphs";
    if(argc!=9 && !fullViewOnly && !exportGraph && !graphTrial && !connected) { std::cerr<<"Usage: benchmark_camera_occlusion MAP TREES FORESTS OUTPUT ROUNDS FRAMES CACHE_METRES FILTER [--full-view-only | --export-visibility | --visibility-graphs BAKE | --connected-portals]\n"; return 1; }
    try {
        const std::filesystem::path out=argv[4]; std::filesystem::create_directories(out);
        const int rounds=std::stoi(argv[5]),frames=std::stoi(argv[6]),cache=std::stoi(argv[7]);
        if(rounds<1 || frames<1 || cache<0) throw std::runtime_error("Invalid trial dimensions");
        if(!glfwInit()) throw std::runtime_error("GLFW unavailable");
        glfwWindowHint(GLFW_VISIBLE,GL_FALSE); glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3); glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
        auto* w=glfwCreateWindow(width,height,"Camera occlusion comparison",nullptr,nullptr);
        if(!w) throw std::runtime_error("OpenGL window unavailable");
        glfwMakeContextCurrent(w); glfwSwapInterval(0); viewer::initializeOpenGL();
        auto model=viewer::loadModel(argv[1]);
        if (graphTrial || exportGraph || connected) {
            const auto root=std::filesystem::path(argv[1]).parent_path();
            if (std::filesystem::exists(root/"poles.instances.json"))
                viewer::appendPoleLayer(model,viewer::loadPoleLayer(root/"poles.instances.json",argv[1]));
            if (std::filesystem::exists(root/"guardrails.glb"))
                viewer::appendStaticModel(model,std::move(viewer::loadGuardrailLayer(root/"guardrails.glb",argv[1]).model));
        }
        const auto panels=viewer::prepareDoorPanels(model);
        auto trees=viewer::loadTreeLayer(argv[2],argv[1]);
        auto physics=std::make_shared<viewer::PhysicsWorld>(); viewer::DoorLayer doors(panels,physics);
        viewer::CollisionWorld collision(model,{},&doors);
        const auto forest=viewer::loadForestLayer(argv[3],argv[1],model,collision,trees);
        viewer::FloorplanLayer floors(model,doors,collision);
        std::vector<std::string> fixtures{"building_way_1339109106_0","building_way_183872195_0"};
        constexpr char furnishedHouse[]="building_way_1016873771_0", secondHouse[]="building_way_857608018_0";
        if (connected) fixtures.insert(fixtures.end(),{furnishedHouse,secondHouse});
        floors.pinBuildings(fixtures);
        floors.update({});
        std::vector<std::size_t> openDoors; auto views=cameras(model,floors,panels,openDoors,graphTrial || connected);
        if (connected) {
            doorToWindow(views,model,floors.resident().at(furnishedHouse),"house-door-toward-camera");
            auto clear=views.back();
            clear.name="house-door-away-from-camera";
            clear.doorAngle=-1.45f;
            views.push_back(std::move(clear));
            doorToWindow(views,model,floors.resident().at(secondHouse),"house-door-to-window");
        }
        viewer::BoxLayer boxes(physics); viewer::GroundItems items(physics);
        viewer::PhysicsScene supports(physics,collision,model.boundsMin,model.boundsMax);
        collision.setBoxes(&boxes); collision.setItemBoxes(&items.collisionBodies());
        const std::array<viewer::Model,viewer::weaponIds.size()> weaponModels{};
        viewer::InteriorObjects objects(model,doors,67);
        viewer::CameraOcclusion general(model,viewer::CameraOcclusionMode::General);
        viewer::CameraOcclusion indoor(model,fullViewOnly ? viewer::CameraOcclusionMode::IndoorFullView : viewer::CameraOcclusionMode::Indoor);
        viewer::Renderer renderer(model,"shaders",&trees,nullptr,&forest);
        if (exportGraph) {
            viewer::trial::exportVisibilityGeometry(model,floors,renderer.cameraBuildingIndex(),argv[1],out/"geometry.json");
            return 0;
        }
        viewer::CameraOcclusion current(model,viewer::CameraOcclusionMode::IndoorFullView), targeted(model);
        std::unique_ptr<viewer::trial::VisibilityGraphTrial> portals, street;
        std::array<viewer::CameraOcclusion*,3> modes{nullptr,&general,&indoor};
        if (connected) {
            modes={nullptr,&current,&targeted};
            names[0]="off"; names[1]="whole"; names[2]="connected";
        }
        if (graphTrial) {
            using Trial=viewer::trial::VisibilityGraphTrial;
            portals=std::make_unique<Trial>(model,Trial::Kind::Portals,argv[10],&renderer.cameraBuildingIndex(),argv[1]);
            street=std::make_unique<Trial>(model,Trial::Kind::Street,argv[10],&renderer.cameraBuildingIndex(),argv[1]);
            modes={&current,portals.get(),street.get()};
            names[0]="current"; names[1]="portals"; names[2]="street";
        }
        renderer.resize(width,height); renderer.setHaze(false); renderer.setGroundFog(false);
        renderer.setTerrainMaterial(viewer::TerrainMaterial::Full); // Compare exact pixels across culling modes.
        if(cache) renderer.setDistantSceneDistance(float(cache));
        std::ofstream times(out/"blocks.csv"), images(out/"images.csv"), poses(out/"views.csv"), metadata(out/"metadata.txt");
        metadata<<glGetString(GL_RENDERER)<<"\n"<<glGetString(GL_VERSION)<<"\nresolution=1280x720\ncache="<<cache<<"\nrounds="<<rounds<<"\nframes="<<frames<<"\n";
        if (graphTrial) metadata << "visibility_graphs=1\nbaseline=indoor_full_view\nbake=" << argv[10] << '\n';
        else if (connected) metadata << "connected_portals=1\nbaseline=indoor_full_view\n";
        else metadata << "indoor_full_view_only=" << fullViewOnly << '\n';
        poses<<"view,x,y,z,yaw,pitch\n"; times<<"view,round,mode,completed_ms,town_calls,trees,active_frames,full_frames,graph_frames\n";
        images<<"view,step,mode,color_bytes_different,depth_pixels_different\n";
        const int order[6][3]={{0,1,2},{2,1,0},{1,2,0},{0,2,1},{2,0,1},{1,0,2}};
        bool selected=false, mismatch=false;
        for (const auto& v:views) {
            if(std::string(argv[8])!="all" && v.name.find(argv[8])==std::string::npos) continue;
            selected=true; const auto start=v.camera.position();
            poses<<v.name<<','<<start.x<<','<<start.y<<','<<start.z<<','<<v.camera.yawDegrees()<<','<<v.camera.pitchDegrees()<<'\n';
            floors.update({start}); renderer.updateFloorplans(floors);
            objects.furnish(floors,collision,supports,boxes,items,0,{start});
            renderer.updateBoxes(boxes); renderer.setGroundItems(items,weaponModels);
            const bool hinge=v.name=="shop-door" || v.name=="shop-threshold";
            auto frame=[&](int step,int total) {
                if(hinge) {
                    const float angle=1.45f*std::clamp(float(step)/std::max(1,total/3),0.f,1.f);
                    for (auto id:openDoors) doors.setAngle(id,angle);
                    renderer.updateDoors(doors); renderer.updateFloorplans(floors);
                }
                const double seconds=(step+warmup)/60.;
                renderer.render(pose(v,step,total),seconds,{},seconds);
            };
            if (v.interiorDoor) doors.setAngle(*v.interiorDoor,v.doorAngle);
            for (auto id:openDoors) doors.setAngle(id,0);
            renderer.updateDoors(doors); renderer.updateFloorplans(floors);
            std::vector<Image> reference;
            for(int mode=0;mode<3;++mode) {
                renderer.setCameraOcclusion(modes[mode]);
                renderer.setDistantSceneCache(cache!=0);
                std::size_t sample=0;
                for(int step=0;step<25;++step) {
                    frame(step,24);
                    if(step%4!=0 && step!=11) continue;
                    auto img=readImage();
                    if(mode==0) reference.push_back(std::move(img));
                    else {
                        const auto& ref=reference.at(sample);
                        std::size_t color=0,depth=0;
                        for(std::size_t i=0;i<img.rgb.size();++i) color+=img.rgb[i]!=ref.rgb[i];
                        for(std::size_t i=0;i<img.depth.size();++i) depth+=img.depth[i]!=ref.depth[i];
                        images<<v.name<<','<<step<<','<<names[mode]<<','<<color<<','<<depth<<'\n';
                        mismatch|=color||depth;
                    }
                    ++sample;
                    if(step==12 || (v.name=="shop-threshold"&&step==24))
                        renderer.writeScreenshot(out/(v.name+"-"+names[mode]+"-"+std::to_string(step)+".ppm"));
                }
            }
            for(int round=0;round<rounds;++round) for(int mode:order[round%6]) {
                auto* trial=modes[mode];
                renderer.setCameraOcclusion(trial); renderer.setDistantSceneCache(cache!=0);
                for(int i=-warmup;i<0;++i) frame(i,frames);
                glFinish(); const auto begin=Clock::now();
                std::size_t draws=0,treesVisible=0,active=0,full=0,used=0;
                for(int i=0;i<frames;++i) {
                    frame(i,frames); glFlush(); draws+=renderer.sceneStats().drawCalls; treesVisible+=renderer.treeStats().visible;
                    if (connected) used+=renderer.sceneStats().portalVisibility;
                    if(graphTrial && mode!=0) used+=(mode==1?portals:street)->usedProof();
                    if(renderer.sceneStats().occludedTiles) { ++active; full+=renderer.sceneStats().fullyCovered; }
                }
                glFinish(); const double ms=std::chrono::duration<double,std::milli>(Clock::now()-begin).count()/frames;
                times<<std::setprecision(9)<<v.name<<','<<round<<','<<names[mode]<<','<<ms<<','<<double(draws)/frames<<','<<double(treesVisible)/frames<<','<<active<<','<<full<<','<<used<<std::endl;
            }
            if (v.interiorDoor) doors.setAngle(*v.interiorDoor,0);
            viewer::Renderer::checkErrors("camera occlusion comparison"); images.flush(); poses.flush();
            std::cout<<v.name<<" finished\n"<<std::flush;
        }
        if(!selected || mismatch) throw std::runtime_error(!selected ? "No matching view" : "Color/depth mismatch; see images.csv");
    } catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
    glfwTerminate();
}
