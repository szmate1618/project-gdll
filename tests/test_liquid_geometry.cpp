#include "liquid_geometry.hpp"

#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
viewer::LiquidContainerConfig can() {
    viewer::LiquidContainerConfig result;
    result.capacityLitres=20.5f;
    result.initialFillLitres=20;
    result.densityKgPerLitre=.74f;
    result.footprint={{-.125f,-.1025f},{.125f,-.1025f},{.125f,.1025f},{-.125f,.1025f}};
    result.bottom=-.2f; result.top=.2f;
    result.opening={{.05f,-.025f},{.1f,-.025f},{.1f,.025f},{.05f,.025f}};
    result.rimHeight=.012f; result.openingDepth=.005f;
    return result;
}
double meshVolume(const std::vector<viewer::LiquidTriangle>& triangles) {
    double result=0;
    for (const auto& t:triangles)
        result+=glm::dot(glm::dvec3(t.a),glm::cross(glm::dvec3(t.b),glm::dvec3(t.c)))/6;
    return result*1000;
}
void verify(const viewer::LiquidContainerConfig& container,float fill,glm::quat rotation) {
    const auto geometry=viewer::liquidGeometry(container,fill,rotation);
    require(std::abs(geometry.volumeLitres-fill)<2e-5,"Clipping changed the liquid volume");
    require(std::abs(meshVolume(geometry.triangles)-fill)<4e-5,"Rendered triangles lost volume or outward winding");
    require(glm::distance(rotation*geometry.surfaceNormal,glm::vec3(0,1,0))<1e-5f,
        "The liquid free surface must stay horizontal in world coordinates");
    for (const auto& triangle:geometry.triangles) {
        require(std::abs(glm::length(triangle.normal)-1)<1e-5f,"Liquid triangle normals must remain normalized");
        for (const auto p:{triangle.a,triangle.b,triangle.c})
            require(glm::dot(geometry.surfaceNormal,p)<=geometry.surfaceOffset+1e-6f,
                "Liquid vertices escaped above the solved surface plane");
        if (glm::dot(triangle.normal,geometry.surfaceNormal)>.99999f)
            require(std::abs(glm::dot(geometry.surfaceNormal,triangle.a)-geometry.surfaceOffset)<1e-6f,
                "The clipped top face does not match the free-surface plane");
    }
}
void volumeAndTilt() {
    const auto container=can();
    for (const float fill:{0.f,.05f,1.f,10.25f,20.f,20.5f}) {
        for (const float angle:{0.f,45.f,90.f,135.f,180.f})
            verify(container,fill,glm::angleAxis(glm::radians(angle),glm::vec3(0,0,1)));
        for (int index=0;index<24;++index)
            verify(container,fill,glm::angleAxis(.317f*index,glm::normalize(glm::vec3(1.f+.19f*index,2.1f,.7f))));
    }
    const auto upright=viewer::liquidGeometry(container,10.25f,{1,0,0,0});
    require(std::abs(upright.surfaceOffset)<1e-6f,"Half of the symmetric can must fill to its middle");
    require(!upright.openingWet,"An upright half-full can must not pour");
    const auto empty=viewer::liquidGeometry(container,0,{1,0,0,0});
    require(empty.triangles.empty() && !empty.openingWet && empty.volumeLitres==0,
        "An empty container must not render or pour liquid");
}
void polygonalPrism() {
    auto container=can(); container.footprint.clear();
    double twiceArea=0;
    for (int index=0;index<9;++index) {
        const float angle=glm::two_pi<float>()*float(index)/9;
        container.footprint.push_back({.08f*std::cos(angle),.065f*std::sin(angle)});
    }
    for (std::size_t index=0;index<container.footprint.size();++index) {
        const auto a=container.footprint[index],b=container.footprint[(index+1)%container.footprint.size()];
        twiceArea+=double(a.x)*b.y-double(a.y)*b.x;
    }
    container.capacityLitres=float(twiceArea*.5*(container.top-container.bottom)*1000);
    container.opening={{-.01f,-.01f},{.01f,-.01f},{.01f,.01f},{-.01f,.01f}};
    for (int index=0;index<40;++index) {
        const float fill=container.capacityLitres*(.01f+.98f*float((index*7)%41)/40);
        verify(container,fill,glm::angleAxis(.223f*index,glm::normalize(glm::vec3(.3f,1.1f,1.7f))));
    }
}
void apertureIntersection() {
    const auto container=can();
    const auto upright=viewer::liquidGeometry(container,20,{1,0,0,0});
    require(!upright.openingWet,"The upright starter fill must stay below the inward aperture sensor");
    const auto full=viewer::liquidGeometry(container,20.5f,{1,0,0,0});
    require(full.openingWet,"The full liquid surface must intersect the opening column");
    require(std::abs(full.pourPoint.y-container.top)<1e-6f,"An upright pour point must lie on the free surface");
    bool tiltedPour=false;
    for (int angle=1;angle<180;++angle) {
        const auto geometry=viewer::liquidGeometry(container,10.25f,glm::angleAxis(glm::radians(float(angle)),glm::vec3(0,0,-1)));
        if (!geometry.openingWet) continue;
        tiltedPour=true;
        require(geometry.pourPoint.y>=container.top-container.openingDepth-1e-6f &&
            geometry.pourPoint.y<=container.top+container.rimHeight+1e-6f &&
            geometry.pourPoint.x>=.05f-1e-6f && geometry.pourPoint.x<=.1f+1e-6f &&
            std::abs(geometry.pourPoint.z)<=.025f+1e-6f,
            "A pouring intersection must stay inside the polygonal opening column");
        require(std::abs(glm::dot(geometry.surfaceNormal,geometry.pourPoint)-geometry.surfaceOffset)<1e-6f,
            "The pouring point must remain on the actual liquid surface");
    }
    require(tiltedPour,"Tilting the can toward its opening must permit pouring");
    const auto inverted=viewer::liquidGeometry(container,10.25f,glm::angleAxis(glm::pi<float>(),glm::vec3(1,0,0)));
    require(!inverted.openingWet,
        "A submerged outlet alone must not pour without the requested surface/column intersection");
}
} // namespace

int main() {
    try {
        volumeAndTilt(); polygonalPrism(); apertureIntersection();
        std::cout<<"Liquid geometry tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr<<error.what()<<'\n'; return 1;
    }
}
