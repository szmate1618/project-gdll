#include "renderer.hpp"
#include "vehicle_layer.hpp"
#include "physics_world.hpp"
#include "collision_world.hpp"
#include "interior_fixture.hpp"
#include <box3d/box3d.h>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
using V = glm::vec3;
namespace fs = std::filesystem;
const fs::path root = DEMO_ROOT;
constexpr float barrierZ = -25.f;
constexpr float barrierX = -.55f;

Model yard() {
    Model model;
    model.materials.emplace_back();
    auto face = [&](V a, V b, V c, V d, V color) {
        interior_fixture::quad(model,a,b,c,d,"terrain");
        for (auto& vertex : model.primitives.back().vertices) vertex.color = glm::vec4(color,1);
    };
    auto strip = [&](float x, float z, float w, float l, V color, float height=.003f) {
        face({x,height,z},{x,height,z+l},{x+w,height,z+l},{x+w,height,z},color);
    };
    strip(-125,-125,250,250,{.135f,.16f,.18f},0);
    const V chalk(.68f,.70f,.68f), yellow(.95f,.48f,.05f), black(.026f,.036f,.042f);
    for (float x : {-2.6f,2.6f}) {
        strip(x,-32,.08f,66,chalk);
        strip(x-.026f,-32,.015f,66,chalk);
        for (int z=-30; z<=30; z+=5) strip(x<0 ? x-.45f : x,z,.53f,.12f,yellow,.005f);
    }
    for (int row=-5; row<=5; ++row)
        for (float sign : {-1.f,1.f}) strip(sign*2.9f-(sign<0 ? 8 : 0),row*5.f,8,.055f,chalk);
    for (int i=0; i<10; ++i) strip(-2.5f+.5f*i,-20,.27f,.24f,yellow);
    // Offset concrete pier with alternating hazard bands on the striking face.
    const float l = barrierX-.33f, r = barrierX+.33f, z = barrierZ+.33f;
    const V concrete(.45f,.45f,.42f);
    face({l,0,z},{r,0,z},{r,1.35f,z},{l,1.35f,z},concrete);
    face({r,0,z},{r,0,z-.66f},{r,1.35f,z-.66f},{r,1.35f,z},concrete);
    face({l,0,z-.66f},{l,0,z},{l,1.35f,z},{l,1.35f,z-.66f},concrete);
    face({r,0,z-.66f},{l,0,z-.66f},{l,1.35f,z-.66f},{r,1.35f,z-.66f},concrete);
    strip(l,z-.66f,.66f,.66f,concrete,1.35f);
    for (int i=0; i<7; ++i) {
        const float h=.16f+i*.12f;
        face({l,h,z+.004f},{r,h+.24f,z+.004f},{r,h+.36f,z+.004f},{l,h+.12f,z+.004f},i%2 ? yellow : black);
    }
    interior_fixture::bounds(model);
    return model;
}

void obstacle(PhysicsWorld& world, V center, V half) {
    auto def=b3DefaultBodyDef();
    def.position={center.x,center.y,center.z};
    const auto body=b3CreateBody(world.id(),&def);
    const auto hull=b3MakeBoxHull(half.x,half.y,half.z);
    auto shape=b3DefaultShapeDef();
    b3CreateHullShape(body,&shape,&hull.base);
}

Camera look(V eye, V target) {
    Camera camera;
    camera.setPosition(eye);
    return camera.aimed(target-eye);
}

struct Yard {
    std::vector<VehicleConfig> types=loadVehicleConfigs(root/"vehicles");
    std::size_t type=0;
    Model model=yard();
    CollisionWorld ground{model};
    std::shared_ptr<PhysicsWorld> world=std::make_shared<PhysicsWorld>();
    std::unique_ptr<VehicleLayer> cars;
    Renderer renderer{model,root/"shaders"};
    double time=0;
    float yaw=-2.33f, tilt=.275f, zoom=.96f;
    bool night=false;

    Yard() {
        obstacle(*world,{0,-.5f,0},{125,.5f,125});
        obstacle(*world,{barrierX,.675f,barrierZ},{.33f,.675f,.33f});
        renderer.setVehicleAssets(root/"assets/vehicles/models",&ground);
        renderer.setHaze(false);
        renderer.setGroundFog(false);
        renderer.setFlashlight(false);
        renderer.setSky(true);
        renderer.setShadows(true);
        renderer.setSunShadowResolution(2048);
        SunLighting light;
        light.direction=glm::normalize(V(-.54f,.8f,-.45f));
        renderer.setLighting(light);
        select("lada_2107");
    }
    void select(const std::string& id) {
        auto it=std::find_if(types.begin(),types.end(),[&](const auto& t){return t.id==id;});
        if (it==types.end()) throw std::runtime_error("Unknown vehicle " + id);
        type=std::size_t(it-types.begin());
        reset();
    }
    void reset(float launch=0) {
        cars=std::make_unique<VehicleLayer>(world,std::vector<VehicleConfig>{types[type]});
        cars->add({0,vehiclePivotHeight,0});
        cars->drive(0,0,0,false);
        if (launch>0) cars->setPose(0,cars->pose(0),{0,0,-launch});
        renderer.updateVehicles(*cars,0);
        time=0;
    }
    void advance(float dt, float throttle=0, float steering=0, bool brake=false) {
        cars->drive(0,throttle,steering,brake);
        world->step(dt,[&](float step){cars->beforeStep(step);time+=step;});
    }
    void stage(int level, bool side=false) {
        auto pose=cars->pose(0);
        pose.damage={};
        const auto size=types[type].dimensions;
        const float speed[]={0,4,10,17,26};
        pose.damage.impact(types[type],{-.41f*size.x,0,(side ? -.15f : -.49f)*size.z},speed[level]);
        cars->setPose(0,pose,cars->velocity(0));
    }
    void render() {
        const auto box=cars->pose(0).chassis;
        const auto size=types[type].dimensions;
        const auto target=box.center+V(0,.44f*size.y-vehiclePivotHeight,-.075f*size.z);
        const auto offset=V(std::sin(yaw)*std::cos(tilt),std::sin(tilt),std::cos(yaw)*std::cos(tilt));
        const auto eye=target+offset*size.z*zoom;
        renderer.render(look(eye,target),time);
    }
};

void capture(Yard& demo, const fs::path& output) {
    demo.renderer.resize(1280,800);
    for (int i=0; i<=4; ++i) {
        demo.stage(i);
        demo.render();
        demo.renderer.writeScreenshot(output/("stage-"+std::to_string(i)+".ppm"));
    }
    demo.yaw=-1.60f;
    demo.zoom=.84f;
    demo.stage(3,true);
    demo.render();
    demo.renderer.writeScreenshot(output/"side.ppm");
    demo.reset(21);
    demo.yaw=-1.80f;
    demo.zoom=1.04f;
    for (int i=0; i<120; ++i) demo.advance(PhysicsWorld::fixedStepSeconds);
    const auto damage=demo.cars->pose(0).damage;
    std::cout<<"After the offset barrier, front panels are "<<damage.level(0)<<" and "<<damage.level(1)<<'\n';
    if (!damage.level(0)) throw std::runtime_error("Missed the offset barrier");
    demo.render();
    demo.renderer.writeScreenshot(output/"impact.ppm");
}

// Slow the camera replay around impact, keeping the simulation at 60 Hz.
void replay(Yard& demo, const fs::path& output) {
    demo.renderer.resize(1280,800);
    demo.reset(21);
    for (int frame=0; frame<180; ++frame) {
        const float orbit=glm::smoothstep(38.f,177.f,float(frame));
        demo.yaw=glm::mix(-1.27f,-1.89f,orbit);
        demo.tilt=glm::mix(.30f,.24f,orbit);
        demo.zoom=glm::mix(1.34f,.91f,orbit);
        if (frame<24 || frame>=90) {
            for (int step=0;step<2;++step) demo.advance(PhysicsWorld::fixedStepSeconds);
        } else if (frame%2==0) demo.advance(PhysicsWorld::fixedStepSeconds);
        demo.render();
        demo.renderer.writeScreenshot(output/("frame-"+std::to_string(frame)+".ppm"));
    }
}

// Blocking queries are only used by this off-screen diagnostic.
void benchmark(Yard& demo) {
    auto& renderer=demo.renderer;
    renderer.resize(1280,800);
    renderer.setShadows(false);
    VehicleLayer fleet(demo.world,demo.types);
    for(int row=0;row<8;++row) for(int col=0;col<12;++col)
        fleet.add({(col-5.5f)*3.9f,vehiclePivotHeight,6.f*row},0,(col+row*3)%demo.types.size());
    renderer.updateVehicles(fleet);
    const auto camera=look({0,5,-8},{0,.8f,9});
    std::cout<<"round,damaged,gpu_ms,visible,draws,triangles,smoke_puffs\n";
    for (int round=0;round<9;++round) for (int pass=0;pass<3;++pass) {
        const int mode=(round+pass)%3;
        for(std::size_t id=0;id<fleet.count();++id) {
            auto pose=fleet.pose(id);
            pose.damage={};
            if (mode==2 || (mode==1 && id%10==6)) pose.damage.impact(fleet.config(id),{-.65f,0,-4},17);
            fleet.setPose(id,pose,{});
        }
        for(int i=0;i<8;++i) renderer.render(camera,i/60.);
        GLuint timer=0;
        glGenQueries(1,&timer);
        glFinish();
        glBeginQuery(GL_TIME_ELAPSED,timer);
        for(int i=0;i<40;++i) renderer.render(camera,i/60.);
        glEndQuery(GL_TIME_ELAPSED);
        GLuint64 ns=0;
        glGetQueryObjectui64v(timer,GL_QUERY_RESULT,&ns);
        glDeleteQueries(1,&timer);
        const auto stats=renderer.vehicleStats();
        std::cout<<round<<','<<(mode==2 ? 96 : mode==1 ? 9 : 0)<<','<<double(ns)/40000000<<','
                 <<stats.levels[0]+stats.levels[1]+stats.levels[2]+stats.levels[3]<<','<<stats.drawCalls
                 <<','<<stats.triangles<<','<<stats.smokePuffs<<'\n';
    }
}

void play(GLFWwindow* window, Yard& demo) {
    std::cout<<"Drive with WASD, brake with Space. Drag to orbit, use Up and Down to zoom.\n"
             <<"Enter launches at the barrier. R resets, Tab changes car, N toggles night.\n"
             <<"0 repairs, 1-4 preview damage. Hold Shift with 1-4 for the side. Esc closes.\n";
    glfwSetWindowUserPointer(window,&demo);
    glfwSetKeyCallback(window,[](GLFWwindow* w,int key,int,int action,int mods) {
        if (action!=GLFW_PRESS) return;
        auto& d=*static_cast<Yard*>(glfwGetWindowUserPointer(w));
        if (key==GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(w,GLFW_TRUE);
        if (key==GLFW_KEY_TAB) { d.type=(d.type+1)%d.types.size(); d.reset(); }
        if (key==GLFW_KEY_R) { d.reset(); d.yaw=-2.33f; d.zoom=.96f; d.tilt=.275f; }
        if (key==GLFW_KEY_ENTER) { d.reset(21); d.yaw=-1.12f; d.zoom=1.12f; }
        if (key==GLFW_KEY_N) { d.night=!d.night; d.renderer.setNight(d.night); }
        if (key>=GLFW_KEY_0 && key<=GLFW_KEY_4) d.stage(key-GLFW_KEY_0,mods&GLFW_MOD_SHIFT);
    });
    double last=glfwGetTime(), x=0, y=0;
    int width=0, height=0;
    std::string title;
    const auto down=[&](int key){return glfwGetKey(window,key)==GLFW_PRESS;};
    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        const double now=glfwGetTime();
        const float dt=float(std::min(now-last,.1));
        last=now;
        int w,h;
        glfwGetFramebufferSize(window,&w,&h);
        if (!w || !h) { glfwWaitEventsTimeout(.1); continue; }
        if (w!=width || h!=height) demo.renderer.resize(width=w,height=h);
        double mx,my;
        glfwGetCursorPos(window,&mx,&my);
        if (glfwGetMouseButton(window,GLFW_MOUSE_BUTTON_LEFT)==GLFW_PRESS) {
            demo.yaw-=float(mx-x)*.008f;
            demo.tilt=std::clamp(demo.tilt+float(my-y)*.005f,.06f,1.42f);
        }
        x=mx; y=my;
        demo.zoom=std::clamp(demo.zoom+dt*(down(GLFW_KEY_DOWN)-down(GLFW_KEY_UP)),.56f,2.4f);
        demo.advance(dt,down(GLFW_KEY_W)-down(GLFW_KEY_S),down(GLFW_KEY_D)-down(GLFW_KEY_A),down(GLFW_KEY_SPACE));
        if (demo.cars->pose(0).chassis.center.y < -3) demo.reset();
        const auto damage=demo.cars->pose(0).damage;
        const auto speed=std::lround(3.6f*glm::length(demo.cars->velocity(0)));
        const bool overheated=damage.leaking() && demo.cars->powertrain(0).rpm==0;
        const auto next=demo.types[demo.type].name+"   |   "+std::to_string(speed)+" km/h   |   "+
            (damage.wrecked() ? "Wrecked" : overheated ? "Overheated" : damage.leaking() ? "Radiator leak" :
             damage.bits ? "Damaged" : "Intact")+
            "   |   Enter crash    0-4 damage    Drag orbit    R reset    Tab model    N night";
        if (next!=title) { title=next; glfwSetWindowTitle(window,title.c_str()); }
        demo.render();
        demo.renderer.present(w,h);
        glfwSwapBuffers(window);
    }
}
} // namespace

int main(int argc,char** argv) {
    const bool interactive=argc==1;
    const bool shots=(argc==3 || argc==4) && std::string(argv[1])=="--capture";
    const bool video=(argc==3 || argc==4) && std::string(argv[1])=="--replay";
    const bool timing=argc==2 && std::string(argv[1])=="--benchmark";
    if (!interactive && !shots && !video && !timing) {
        std::cerr<<"Usage: vehicle_damage_demo [--capture or --replay DIRECTORY [vehicle_id] | --benchmark]\n";
        return 1;
    }
    glfwSetErrorCallback([](int, const char* text){ std::cerr<<text<<'\n'; });
    if (!glfwInit()) return 1;
    glfwWindowHint(GLFW_VISIBLE,interactive);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window=glfwCreateWindow(1280,800,"Crash yard",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 1; }
    int result=0;
    try {
        glfwMakeContextCurrent(window);
        viewer::initializeOpenGL();
        glfwSwapInterval(interactive ? 1 : 0);
        std::cerr<<glGetString(GL_RENDERER)<<'\n';
        Yard demo;
        if (argc==4) demo.select(argv[3]);
        if (shots) capture(demo,argv[2]);
        else if (video) replay(demo,argv[2]);
        else if (timing) benchmark(demo);
        else play(window,demo);
        viewer::Renderer::checkErrors("vehicle damage demo");
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; result=1; }
    glfwDestroyWindow(window);
    glfwTerminate();
    return result;
}
