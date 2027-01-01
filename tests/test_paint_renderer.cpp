#include "renderer.hpp"
#include "collision_world.hpp"
#include "inventory/item_config.hpp"
#include "inventory/inventory_config.hpp"
#include "gui/hud.hpp"
#include "spray_paint.hpp"
#include "weapon_overlay.hpp"
#include "interior_fixture.hpp"
#include <GLFW/glfw3.h>
#include <iostream>
#include <stdexcept>

namespace {
using namespace viewer;
void require(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}
std::array<unsigned char,4> center() {
    std::array<unsigned char,4> pixel{};
    glReadPixels(400,300,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel.data());
    return pixel;
}

void checkPaint(const std::filesystem::path& root,const std::filesystem::path& models,const std::string& capture) {
    for (const auto& color:sprayColors) {
        const auto item=loadItem(root/"storage/items",color.id);
        require(item.liquidFillLitres()==sprayCapacityLitres && !item.inventory().model.parts.empty(),"Can unavailable");
    }
    Model room;
    room.materials.push_back({});
    room.materials.front().baseColor={.45f,.46f,.48f,1};
    interior_fixture::quad(room,{-3,0,0},{3,0,0},{3,3,0},{-3,3,0},"wall");
    interior_fixture::quad(room,{-3,0,0},{-3,0,3},{3,0,3},{3,0,0},"floor");
    interior_fixture::bounds(room);
    CollisionWorld world(room);
    Camera camera;
    camera.setPosition({0,1.5f,1.5f}); camera.setOrientation(-90,0);
    Renderer renderer(room,root/"shaders");
    PaintLayer layer;
    renderer.setSprayPaint(world,layer);
    GLuint query;
    glGenQueries(1,&query);
    const auto resize = [&](int width) {
        glBeginQuery(GL_PRIMITIVES_GENERATED,query);
        renderer.resize(width,600);
        glEndQuery(GL_PRIMITIVES_GENERATED);
        GLuint count=0;
        glGetQueryObjectuiv(query,GL_QUERY_RESULT,&count);
        return count;
    };
    require(resize(799)==2 && resize(800)==0,"Expected a single six-vertex paint draw during loading");
    glDeleteQueries(1,&query);
    require(layer.strokes.empty() && layer.bullets.marks().empty() && layer.bullets.previews.empty(),
            "Paint preparation changed the world");
    renderer.setShadows(false); renderer.setHaze(false);
    renderer.setGroundFog(false); renderer.setFlashlight(false);
    SprayBrush brush;
    const auto spray=[&](float x,float y,std::uint8_t color=0) {
        const auto direction=glm::normalize(glm::vec3(x,y,-1.5f));
        const auto hit=brush.sample(world,camera.position(),direction,color,1.f/60);
        require(hit.has_value(),"Missing wall");
        layer.strokes.push_back(*hit);
    };
    for (const auto mode:{SceneDepthMode::Conventional24,SceneDepthMode::Reversed32}) {
        renderer.setSceneDepthMode(mode);
        renderer.render(camera);
        const auto clean=center();
        spray(0,0);
        renderer.render(camera);
        const auto first=center();
        for (int i=0;i<20;++i) spray(0,0);
        renderer.render(camera);
        const auto red=center();
        require(first[1]<clean[1] && red[1]<first[1] && red[0]>red[1]*2,"Red coverage did not build up");
        for (int i=0;i<20;++i) spray(0,0,2);
        renderer.render(camera);
        const auto blue=center();
        require(blue[2]>blue[0]*2,"New paint must cover older paint");
        for (int i=0;i<20;++i) spray(0,0,sprayColorIndex("spray_beige"));
        renderer.render(camera);
        const auto beige=center();
        require(beige[0]>beige[1] && beige[1]>beige[2] && beige[2]>red[2],"Beige paint lost its warm tint");
        layer.clear(); brush.lift();
        renderer.render(camera);
        require(center()==clean,"World reset retained paint");
        const auto impact=world.tracePellet(camera.position(),{0,0,-1},1.732f);
        require(impact.building.has_value(),"Missing bullet receiver");
        layer.bullets.previews.push_back({*impact.building,1});
        renderer.render(camera);
        require(center()[0]<clean[0]/2,"Bullet preview missing");
        layer.bullets.acknowledge(1);
        layer.bullets.insert({*impact.building,1});
        renderer.render(camera);
        require(center()[0]<clean[0]/2,"Confirmed bullet mark missing");
        if (!capture.empty()) {
            for (int i=1;i<=12;++i) {
                const auto mark=world.tracePellet(camera.position(),
                    {.09f*std::sin(17.f*i),.08f*std::cos(3.f*i),-1.f},1.732f);
                require(mark.building.has_value(),"Missing wall in impact pattern");
                layer.bullets.insert({*mark.building,std::uint32_t(1+i)});
            }
            auto close=camera;
            close.setPosition({0,1.5f,.39f});
            renderer.render(close);
            renderer.writeScreenshot(capture+"-bullets.ppm");
        }
        // Fill the cache out of view. The center mark survives until the
        // first overflow, which must also retire its cached geometry.
        const BuildingHit distant{{100,1,0},{0,0,1}};
        for (auto id=layer.bullets.marks().back().id+1;id<=BulletHoles::capacity;++id)
            layer.bullets.insert({distant,id});
        renderer.render(camera,3600.);
        require(center()[0]<clean[0]/2,"Full cache lost the oldest mark prematurely");
        layer.bullets.insert({distant,BulletHoles::capacity+1});
        renderer.render(camera,3600.);
        require(center()==clean,"Evicted bullet decal remained");
        layer.clear();
    }
    const auto down=camera.aimed({0,-1,-.15f});
    for (int i=0;i<20;++i) {
        const auto dot=brush.sample(world,down.position(),down.direction(),2,1.f/60);
        require(dot && dot->normal.y>.99f,"Missing floor");
        layer.strokes.push_back(*dot);
    }
    renderer.render(down);
    const auto floor=center();
    require(floor[2]>floor[0]*2,"Paint missing from the floor");
    if (!capture.empty()) {
        for (int i=0;i<=52;++i) spray(-.78f+i*.027f,.08f+.032f*std::sin(i*.1f));
        brush.lift();
        for (int i=0;i<=18;++i) spray(.13f+.028f*i,.43f-.021f*i);
        for (int i=0;i<=18;++i) spray(.64f-.025f*i,.05f-.022f*i);
        brush.lift();
        for (int i=0;i<=35;++i) spray(-.71f+.024f*i,-.37f+.05f*std::sin(i*.16f),sprayColorIndex("spray_white"));
        brush.lift();
        for (int i=0;i<=35;++i) spray(-.71f+.024f*i,-.55f+.05f*std::sin(i*.16f),sprayColorIndex("spray_beige"));
        WeaponOverlay overlay(root/"shaders",models);
        auto inventory=loadPlayerInventory(root);
        const auto can=inventory.definition("spray_beige")->withLiquidFill(.357f);
        require(inventory.insert(can,0,{"backpack/tactical_backpack/main",3,8}),"Missing pocket for can preview");
        Hud hud(root/"ui",inventory,models);
        HudState state;
        state.slot=firstSpraySlot+can.sprayColor(); state.mode="ITEM"; state.equipment=sprayLabel(can);
        for (int i=0;i<20;++i) {
            renderer.render(camera);
            overlay.draw(state.slot,800,600);
            hud.draw(state,800,600);
        }
        renderer.writeScreenshot(capture+".ppm");
    }
    require(glGetError()==GL_NO_ERROR,"GL error in paint pass");
}
}

int main(int argc,char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3); glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window=glfwCreateWindow(800,600,"Spray paint",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window);
    int status=0;
    try {
        viewer::initializeOpenGL();
        std::cout<<glGetString(GL_RENDERER)<<'\n';
        const std::filesystem::path root(argc>2 ? argv[2] : VIEWER_ITEM_ROOT);
        checkPaint(root,argc>2 ? root/"assets/weapons" : std::filesystem::path(VIEWER_WEAPON_ASSETS),argc>1 ? argv[1] : "");
    } catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; status=1; }
    glfwDestroyWindow(window); glfwTerminate();
    return status;
}
