#include "renderer.hpp"
#include "vehicle_layer.hpp"
#include "physics_world.hpp"
#include "interior_fixture.hpp"
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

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
    require(different<a.size()/1000,"Instanced image differs from individual draws beyond rasterization tolerance");
}
void move(viewer::VehicleLayer& cars,std::size_t id,glm::vec3 delta) {
    auto pose=cars.pose(id);pose.chassis.center+=delta;
    for(auto& wheel:pose.wheels) wheel[3]+=glm::vec4(delta,0);
    cars.setPose(id,pose,{});
}
bool validateAssets(const std::filesystem::path& models,const viewer::VehicleConfig& type) {
    auto levels=viewer::loadVehicleLods(models,type.id,&type);
    require(levels.size()==4,"Prepared asset type failed validation");
    if(type.id=="ural_4320") for(const auto& level:levels) {
        std::size_t triangles=0;
        for(const auto& primitive:level.primitives) triangles+=primitive.indices.size()/3;
        require(triangles>0 && triangles<=3000,"Ural mesh exceeds its 3000-triangle budget");
    }
    for (std::size_t i=1;i<levels.size();++i)
        require(std::none_of(levels[i].draws.begin(),levels[i].draws.end(),viewer::isVehicleWheelDraw),
                "A distant vehicle has separate wheel draws");
    if (type.id=="ural_4320" || type.id=="volkswagen_golf_mk1_1983") {
        require(levels[0].draws.size()==2,"Rebuild vehicle LoDs to include the rolling wheels");
        const auto rolling=viewer::prepareRollingWheels(levels[0],type);
        const bool truck=type.id=="ural_4320";
        require(rolling && rolling->offsets.size()==(truck ? 6u : 4u),"Missing road wheel or invalid shared atlas");
        require(levels[0].draws.size()==1 && levels[0].primitives.size()==1 &&
                levels[0].primitives[0].indices.size()==(truck ? 3000u : 904u)*3,
                "Stationary wheels must rejoin their original chassis batch");
        const auto mesh=viewer::rollingWheelMesh(*rolling);
        const auto triangles=(rolling->bodyIndices+rolling->offsets.size()*mesh.indices.size())/3;
        require(truck ? triangles<=3800 : triangles==904,"Unexpected triangle budget for a rolling car");
        if (truck) {
            require(std::abs(rolling->offsets[2].z+.7f)<.001f && std::abs(rolling->offsets[4].z-.7f)<.001f,
                    "Rear wheels are not centered about the bogie");
        } else {
            require(std::abs(type.wheels[2].z+rolling->offsets[2].z-1.3207f)<.001f,
                    "Golf wheel lost its original arch alignment");
        }
        return false;
    }
    const bool separated = std::any_of(levels[0].draws.begin(),levels[0].draws.end(),viewer::isVehicleWheelDraw);
    const auto profile = viewer::vehicleWheelProfile(levels[0]);
    require(separated==profile.has_value(),"Incomplete LOD0 wheel profile");
    if (profile) {
        for (const auto& wheel : profile->tires)
            require(std::abs(wheel.center.y-wheel.radius+viewer::vehiclePivotHeight)<.0002f,
                    "Close tire lost contact with the fitted ground plane");
        if (type.id=="lada_2107")
            require(profile->caps.size()==4*5*3,"The Lada must retain all four five-triangle hubcaps");
    }
    return separated;
}
void rollingChecks(viewer::Renderer& renderer,viewer::VehicleLayer& cars,const std::filesystem::path& output) {
    const auto& type=cars.config(0);
    viewer::Camera camera;
    lookAt(camera,{6,2,-4},{0,1,0});
    renderer.render(camera);
    const auto parked=pixels();
    require(renderer.vehicleStats().drawCalls==1 && !renderer.vehicleStats().residentWheelSets,
            "A resting car must keep a single draw and no close wheel allocation");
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
            renderer.vehicleStats().wheelUploads==1 && renderer.vehicleStats().drawCalls==2,
            "Wheel-only update must change the image in one extra draw");
    renderer.writeScreenshot(output/(type.id+"-rolling.ppm"));
    renderer.setVehicleInstancing(false);renderer.render(camera);equivalent(moving,pixels());
    renderer.setVehicleInstancing(true);
    renderer.setSurfaceBuffer(true);renderer.render(camera);
    require(renderer.sceneStats().surfaces.vehicleDraws==2 && renderer.vehicleStats().posedWheelCars==1,
            "Surface buffer lost animated wheels");
    renderer.setSurfaceBuffer(false);
    renderer.setSkipHighestDetail(true); renderer.render(camera); renderer.render(camera);
    require(!renderer.vehicleStats().posedWheelCars && !renderer.vehicleStats().residentWheelSets,
            "LOD1 must release animated wheels");
    renderer.setSkipHighestDetail(false); renderer.render(camera);
    require(renderer.vehicleStats().wheelUploads==1,"Returning to LOD0 must restore one wheel mesh");
    cars.add({-4,.8f,0});poseCar(1,-.28f);
    lookAt(camera,{0,4,-10},{-2,1,0});
    renderer.setShadows(true);renderer.render(camera);
    require(renderer.vehicleStats().drawCalls==2 && renderer.vehicleStats().posedWheelCars==2 &&
            renderer.vehicleStats().wheelUploads==0,"Wheel calls or uploads grew with the number of cars");
    const auto two=pixels();
    renderer.setVehicleInstancing(false);renderer.render(camera);equivalent(two,pixels());
    renderer.setVehicleInstancing(true);renderer.setShadows(false);
    renderer.setVehicleDistanceDetail(false);
    cars.add({4,.8f,0});
    renderer.render(camera);
    require(renderer.vehicleStats().drawCalls==3 && renderer.vehicleStats().posedWheelCars==2,
            "Mixed parked and moving cars duplicated or lost the original tires");
    lookAt(camera,{0,3,-30},{0,1,0});renderer.render(camera);renderer.render(camera);
    require(!renderer.vehicleStats().residentWheelSets && !renderer.vehicleStats().posedWheelCars &&
            renderer.vehicleStats().drawCalls==1,"Forced LOD0 kept distant wheels active");
    renderer.setVehicleDistanceDetail(true);
}
void run(const std::filesystem::path& models,const std::filesystem::path& configs,const std::filesystem::path& output) {
    std::filesystem::create_directories(output);
    viewer::Model scene; scene.materials.push_back({});
    interior_fixture::quad(scene,{-400,0,-400},{-400,0,400},{400,0,400},{400,0,-400},"terrain");
    interior_fixture::bounds(scene);
    auto physics=std::make_shared<viewer::PhysicsWorld>();
    viewer::Renderer renderer(scene,VIEWER_SHADER_DIR);
    renderer.resize(960,640); renderer.setHaze(false); renderer.setGroundFog(false); renderer.setShadows(false);
    renderer.setVehicleAssets(models);
    const auto types=viewer::loadVehicleConfigs(configs);
    {
        viewer::Camera camera;
        lookAt(camera,{0,3,-25},{0,1,-50});
        renderer.render(camera);
        const auto emptyStreet=pixels();
        viewer::VehicleLayer behind(physics,types);
        behind.add({0,.8f,0});
        renderer.updateVehicles(behind);
        renderer.render(camera);
        const auto& stats=renderer.vehicleStats();
        require(stats.boundsUpdated==1 && stats.drawCalls==0 && stats.triangles==0,
                "Loading an offscreen car must only count its new bounds");
        require(pixels()==emptyStreet,"First vehicle upload changed the street behind the camera");
    }
    for(const auto& type:types) {
        const auto detailedWheels=validateAssets(models,type);
        viewer::VehicleLayer car(physics,{type}); car.add({0,.8f,0});
        renderer.setVehicleInstancing(false);
        renderer.updateVehicles(car);
        viewer::Camera camera;
        lookAt(camera,{0,2,-40},{0,1,0}); renderer.render(camera);
        require(renderer.vehicleStats().wheelUploads==0 && renderer.vehicleStats().roundedWheelCars==0,
                "Distant cars generated detailed tires");
        lookAt(camera,{5,3,-6},{0,1,0}); renderer.render(camera);
        require(renderer.vehicleStats().wheelUploads==std::size_t(detailedWheels),
                "Wheel mesh must upload on the first close draw");
        const auto reference=pixels();
        renderer.setVehicleInstancing(true);renderer.render(camera);
        equivalent(reference,pixels());
        require(renderer.vehicleStats().boundsUpdated==0,"Unchanged car unnecessarily refitted its bounds");
        const auto near=renderer.vehicleStats();
        require(near.levels[0]==1 && near.drawCalls>0,"Near car did not draw LOD0");
        require(near.roundedWheelCars==std::size_t(detailedWheels) && near.wheelUploads==0,
                "Instancing dropped or re-uploaded close wheels");
        renderer.setSurfaceBuffer(true);
        renderer.render(camera);
        const auto& compact=renderer.vehicleStats();
        require(renderer.sceneStats().surfaces.vehicleDraws+near.transparentDrawCalls==near.drawCalls &&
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
        if (type.id == "japanese_kei_truck_1990s" || type.id == "ural_4320") {
            const auto eye = car.pose(0).chassis.center + type.seats[0].eyePosition;
            lookAt(camera,eye,eye+glm::vec3(0,0,-10));
            renderer.updateVehicles(car,0); renderer.render(camera);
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
        require(renderer.vehicleStats().levels[0]==1,"Occupied car lost near detail");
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
        if (type.id=="ural_4320" || type.id=="volkswagen_golf_mk1_1983")
            rollingChecks(renderer,car,output);
        if (detailedWheels && type.id=="toyota_corolla_1999") {
            // Same type and level, two instances sharing the close wheels
            // and one physically distant instance retaining its original set.
            car.add({-3,.8f,0});
            car.add({6,.8f,-28});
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
    }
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
