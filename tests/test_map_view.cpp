#include "map_view.hpp"
#include "map_layers.hpp"
#include "crop_layer.hpp"
#include "forest_layer.hpp"
#include "minimap_fixture.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void near(glm::dvec2 actual, glm::dvec2 expected, const char* message, double tolerance = 1e-5) {
    require(glm::length(actual-expected) < tolerance,message);
}
void click(viewer::MapView& view, glm::dvec2 screen) { view.move(screen); view.press(); view.release(); }
void markerEdges() {
    viewer::MapView view;
    view.setSource(viewer::findMinimapSource(minimapFixture()));
    view.setViewport({10,20},{400,400});
    // The 400 x 300 m image is letterboxed. The right edge is at X = 200 m.
    const auto visible = [&](glm::dvec2 point) {
        const auto north = view.marker(point,-90), west = view.marker(point,180);
        require(north && west && !north->atEdge && !west->atEdge, "Visible player labeled offscreen");
        near(north->position, view.screenAt(point), "Marker projection lost the player's position");
        near(north->direction,{0,-1},"Near-border north heading was replaced by a bearing");
        near(west->direction,{-1,0},"Near-border marker ignored a turn to the west");
    };
    visible({192,0});
    visible({200,0});
    visible({-200,-150});
    visible({200,150});
    const auto below = view.marker({0,150.01},-90);
    require(below && below->atEdge, "Letterbox area counted as visible terrain");
    near(below->direction,{0,1},"Offscreen player must point south even when facing north");

    view.setViewport({10,20},{400,300},2);
    view.zoomAt({210,170},1);
    view.centerOn({-20,0}); // The visible east boundary is now X = 140 m.
    visible({139,0});
    const auto outside = view.marker({141,0},180);
    require(outside && outside->atEdge, "Zoomed map lost its offscreen indicator");
    near(outside->direction,{1,0},"Offscreen player must point east even when facing west");
}
void fenceOpenings() {
    const auto gaps = [](viewer::MapBoundary panels) {
        viewer::Model model;
        for (auto [a,b] : panels) {
            auto& panel = model.primitives.emplace_back();
            for (auto p : {a,b,b,a}) panel.vertices.emplace_back().position = {p.x,0,p.y};
            panel.vertices[2].position.y = panel.vertices[3].position.y = 2;
            panel.indices = {0,1,2,2,3,0};
            model.draws.push_back({model.primitives.size()-1,glm::mat4(1),"fence"});
            model.draws.back().fence = true;
        }
        return viewer::prepareMapLayers(model,nullptr,nullptr).openings;
    };
    const auto contains = [](const auto& points, glm::vec2 p) {
        return std::any_of(points.begin(),points.end(),[&](auto q){ return glm::distance(p,q)<1e-4f; });
    };
    const viewer::MapEdge end{{0,-20},{0,0}};
    require(gaps({end,{{0,.45f},{0,20}}}).empty(),"Too narrow for sideways movement");
    const auto corner = gaps({end,{{.464f,0},{20,0}},{{0,12},{0,30}}});
    require(contains(corner,{.232f,0}) && contains(corner,{0,6}),
            "Corner squeeze or second opening at the same endpoint lost");
    require(gaps({end,{{0,12.1f},{0,30}}}).empty(),"Gap exceeds search distance");
    const auto across = gaps({end,{{-40,.5f},{40,.5f}}});
    const auto seam = gaps({end,{{-40,.5f},{0,.5f}},{{0,.5f},{40,.5f}}});
    require(across.size()==1 && contains(across,{0,.25f}) && across==seam,
            "T-shaped gap must survive panel subdivision");
    const auto parallel = gaps({end,{{1,-20},{1,0}}});
    require(contains(parallel,{.5f,-20}) && contains(parallel,{.5f,0}),"Parallel fence ends missed");
}
}
int main() {
    try {
        fenceOpenings();
        markerEdges();
        auto model = minimapFixture();
        model.draws.front().name = "water_surface_pond";
        for (float start : {0.f,13.f}) {
            auto& panel = model.primitives.emplace_back();
            for (auto p : {glm::vec3(0,0,0),glm::vec3(10,0,0),glm::vec3(10,2,0),glm::vec3(0,2,0)})
                panel.vertices.emplace_back().position = p;
            panel.indices = {0,1,2,2,3,0};
            model.draws.push_back({model.primitives.size()-1,glm::translate(glm::mat4(1),{start,0,5}),"fence"});
            model.draws.back().fence = true;
        }
        // A bridge grip is a flat strip above a vertical fence panel.
        auto& rail = model.primitives.at(1);
        for (auto p : {glm::vec3(0,2,-.04f),glm::vec3(10,2,-.04f),glm::vec3(10,2,.04f),glm::vec3(0,2,.04f)})
            rail.vertices.emplace_back().position = p;
        rail.indices.insert(rail.indices.end(),{4,5,6,6,7,4});
        viewer::ForestLayer forest;
        auto& patch = forest.patches.emplace_back();
        patch.footprint.exterior = {{0,0},{10,0},{10,10},{0,10},{0,0}};
        patch.footprint.holes = {{{2,2},{2,4},{4,4},{4,2},{2,2}}};
        forest.patches.emplace_back().footprint.exterior = {{10,0},{20,0},{20,10},{10,10},{10,0}};
        viewer::CropLayout crops;
        auto& field = crops.fields.emplace_back();
        for (double x : {0.,8.})
            field.cells.emplace_back().footprint.exterior = {{x,0},{x+8,0},{x+8,8},{x,8},{x,0}};
        const auto layers = viewer::prepareMapLayers(model,&forest,&crops);
        require(layers.water.at(0).size()==4,"Water diagonal leaked into shoreline");
        require(layers.forest.at(0).size()==10,"Forest tile seam or missing clearing");
        require(layers.vegetation.at(0).size()==6 && layers.vegetation.at(0)[0].a.y==-8,"Field seam or inverted north");
        require(layers.fences.size()==2 && layers.openings.size()==1,"Duplicate panels or missing opening");
        near(layers.openings[0],{11.5,5},"Transformed gate midpoint");
        viewer::MapView view;
        // Máriabesnyő covers one column of four kilometre squares.
        auto campaign = minimapFixture();
        for (auto& vertex : campaign.primitives.front().vertices) {
            vertex.position.x *= 2.5f;
            vertex.position.z *= 4000.f/300.f;
        }
        view.setSource(viewer::findMinimapSource(campaign));
        view.setViewport({0,0},{600,400});
        near(view.screenAt({-500,-2000}),{250,0},"Campaign northwest corner is wrong");
        near(view.screenAt({500,2000}),{350,400},"Campaign map must preserve its 1:4 aspect ratio");
        view.setSource(viewer::findMinimapSource(minimapFixture()));
        view.setViewport({100,50},{600,400});
        require(!view.worldAt({120,200}),"Letterbox margin accepted as a map coordinate");
        near(*view.worldAt({400-800./3,50}),{-200,-150},"Northwest coordinate is wrong");
        near(*view.worldAt({400+800./3,450}),{200,150},"Southeast coordinate is wrong");
        near(view.screenAt({75,75})-view.screenAt({0,0}),{100,100},"Map must use equal pixels per metre");
        near(view.screenAt({0,0}),{400,250},"Map center is wrong");
        view.zoomAt({450,200},4);
        near(*view.worldAt({450,200}),{37.5,-37.5},"Zoom did not preserve position under pointer");
        view.zoomAt({150,0},10);
        require(view.zoom() < 3,"Wheel outside map changed zoom");
        view.zoomAt({450,200},-32);
        require(view.zoom() == 1,"Zoom out did not stop at full image");
        near(view.imageRegion()->offset,{400-800./3,50},"Full-image fitting changed after zoom");

        view.beginMeasurement();
        click(view,{120,200});
        require(view.points().empty(),"Measurement started in an image margin");
        click(view,view.screenAt({-100,0}));
        click(view,view.screenAt({-100,0}));
        require(view.points().size()==1&&view.measuring(),"Single-point click finished or duplicated the start");
        click(view,view.screenAt({0,0}));
        view.move(view.screenAt({0,100}));
        near(*view.preview(),{0,100},"Preview uses wrong world coordinate");
        require(std::abs(view.distance()-100)<1e-5,"Preview changed committed distance");
        click(view,view.screenAt({0,100}));
        require(std::abs(view.distance()-200)<1e-5,"Multiple segment lengths are not summed in metres");
        view.undo();
        require(view.measuring()&&view.points().size()==2,"Right click did not undo just the last point");
        view.move(view.screenAt({0,0})+glm::dvec2(5,0));
        require(view.finishing()&&!view.preview(),"Last point lacks generous finish hit target");
        view.press(); view.release();
        require(!view.measuring()&&view.points().size()==2,"Last point click did not finish");
        view.undo(); view.cancel();
        require(view.points().size()==2,"Finished measurement lost on right click or close");

        // Completed vertices are editable; abandoning an edit restores it.
        view.move(view.screenAt({0,0})); view.press(); view.move(view.screenAt({0,100})); view.cancel();
        near(view.points().back(),{0,0},"Cancelled point edit was committed");
        view.move(view.screenAt({0,0})); view.press(); view.move(view.screenAt({0,100})); view.release();
        near(view.points().back(),{0,100},"Finished point could not be dragged");

        view.beginMeasurement(); click(view,view.screenAt({-100,0}));
        view.move({400,220}); view.press(); view.move({430,230}); view.move({400,220}); view.release();
        require(view.points().size()==1,"Pan out and back was mistaken for a point click");
        view.undo();
        require(view.points().empty()&&!view.measuring(),"Undoing start did not cancel measurement");
        view.beginMeasurement(); click(view,view.screenAt({0,0})); view.cancel();
        require(view.points().empty(),"Closing map retained unfinished points");

        // Panning really changes the world under the pointer, and image edges
        // constrain it even after an extreme drag. Resizing cancels a gesture.
        view.zoomAt({400,250},4);
        const auto before = *view.worldAt({400,250});
        view.move({400,250}); view.press(); view.move({440,250}); view.release();
        require(view.worldAt({400,250})->x < before.x,"Dragging right did not move the map right");
        view.move({400,250}); view.press(); view.move({100000,100000}); view.release();
        const auto region = view.imageRegion();
        require(region->uvOrigin.x>=-1e-10&&region->uvOrigin.y>=-1e-10&&
                region->uvOrigin.x+region->uvExtent.x<=1.000001&&region->uvOrigin.y+region->uvExtent.y<=1.000001,
                "Panning exposed coordinates outside imagery");
        view.beginMeasurement(); view.move({400,250}); view.press();
        view.setViewport({50,25},{300,200},.5); view.release();
        require(view.points().empty(),"Resizing turned a press into a point");
        view.cancel(); view.zoomAt({200,125},-32);

        const auto north = view.marker({0,0},-90), east = view.marker({0,0},0);
        near(north->direction,{0,-1},"North-facing triangle points the wrong way");
        near(east->direction,{1,0},"East-facing triangle points the wrong way");
        const auto remote = view.marker({10000,0},-90);
        require(remote&&remote->atEdge&&remote->direction.x>0,"Offscreen marker did not point toward player");

        require(viewer::mapBearingDegrees(-90) == 0 && viewer::mapBearingDegrees(0) == 90 &&
                viewer::mapBearingDegrees(90) == 180 && viewer::mapBearingDegrees(180) == 270,
                "Compass cardinal directions must agree with runtime map north");
        const auto miniSelf = viewer::minimapMarker({20,30}, -90, {20,30}, {100,50}, {120,120});
        require(miniSelf && !miniSelf->atEdge, "Local minimap player must remain in view");
        near(miniSelf->position, {160,110}, "Minimap local player must be centered");
        near(miniSelf->direction, {0,-1}, "Minimap local triangle must face north");
        const auto miniRemote = viewer::minimapMarker({10020,30}, 0, {20,30}, {100,50}, {120,120});
        require(miniRemote && miniRemote->atEdge, "Offscreen minimap player must use an edge marker");
        near(miniRemote->position, {213,110}, "Offscreen east player must stay inside the right border");
        const auto miniNorth = viewer::minimapMarker({20,-70}, -90, {20,30}, {100,50}, {120,120});
        near(miniNorth->position, {160,70}, "North minimap player must appear above the local player");
        view.setViewport({0,0},{400,300}); view.zoomAt({200,150},4); view.centerOn({20,10});
        near(view.screenAt({20,10}), {200,150}, "Center on player must use the viewport center when coverage allows it");
        view.centerOn({200,150});
        near(view.screenAt({200,150}), {400,300}, "Centering at the map edge must clamp to imagery coverage");
        auto transformed = minimapFixture();
        transformed.draws[0].transform = glm::translate(glm::mat4(1),{430,12,-810}) *
            glm::rotate(glm::mat4(1),glm::radians(90.f),{0,1,0}) * glm::scale(glm::mat4(1),{-2,1,3});
        view.setSource(viewer::findMinimapSource(transformed));
        view.setViewport({0,0},{400,400});
        // The authored rotation is stored in a float32 scene-node matrix.
        near(view.imageRegion()->size,{400.*8/9,400},"Transformed metre aspect is wrong",1e-3);
        near(*view.worldAt(view.imageRegion()->offset),{-20,-1210},"Reflected/rotated image mapping lost node transform",1e-3);
        near(*view.worldAt(view.imageRegion()->offset+view.imageRegion()->size),{880,-410},"Transformed image southeast is wrong",1e-3);
        const auto transformedNorth = view.marker({430,-810},-90);
        near(transformedNorth->direction,{-1,0},"Marker heading ignored transformed imagery");
        view.beginMeasurement(glm::dvec2(430,-810));
        require(view.points().size()==1,"Start at player did not place start");
        view.setSource({});
        require(!view.imageRegion()&&!view.worldAt({200,200})&&!view.marker({0,0},0)&&view.points().empty(),"Source removal left stale map state");
        std::cout << "Map view checks passed\n";
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
