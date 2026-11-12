#include "liquid_geometry.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace viewer {
namespace {
using Point = glm::dvec3;
using Polygon = std::vector<Point>;
using Faces = std::vector<Polygon>;
constexpr double planeTolerance = 1e-11;

void appendDistinct(Polygon& points, Point point) {
    for (const auto existing : points)
        if (glm::dot(existing-point,existing-point)<1e-20) return;
    points.push_back(point);
}

Polygon clipPolygon(const Polygon& polygon, Point normal, double offset, Polygon* section = nullptr) {
    Polygon result;
    if (polygon.empty()) return result;
    for (std::size_t index=0; index<polygon.size(); ++index) {
        const auto a=polygon[index],b=polygon[(index+1)%polygon.size()];
        const double da=glm::dot(normal,a)-offset,db=glm::dot(normal,b)-offset;
        const bool insideA=da<=planeTolerance,insideB=db<=planeTolerance;
        if (insideA) appendDistinct(result,a);
        if (section && std::abs(da)<=planeTolerance) appendDistinct(*section,a);
        if (insideA==insideB) continue;
        const auto point=a+(b-a)*std::clamp(da/(da-db),0.0,1.0);
        appendDistinct(result,point);
        if (section) appendDistinct(*section,point);
    }
    return result;
}

void orderSection(Polygon& points,Point normal) {
    if (points.size()<3) return;
    Point center(0);
    for (const auto point:points) center+=point;
    center/=double(points.size());
    const auto axis=std::abs(normal.x)<.8 ? Point(1,0,0) : Point(0,0,1);
    const auto u=glm::normalize(glm::cross(axis,normal)),v=glm::cross(normal,u);
    std::sort(points.begin(),points.end(),[&](Point a,Point b) {
        const auto da=a-center,db=b-center;
        return std::atan2(glm::dot(da,v),glm::dot(da,u))<std::atan2(glm::dot(db,v),glm::dot(db,u));
    });
}

Faces prism(const LiquidContainerConfig& container) {
    Faces result;
    Polygon bottom,top;
    for (const auto p:container.footprint) {
        bottom.emplace_back(p.x,container.bottom,p.y);
        top.emplace_back(p.x,container.top,p.y);
    }
    // A CCW X/Z polygon faces -Y; reverse the top for outward winding.
    result.push_back(bottom);
    std::reverse(top.begin(),top.end());
    result.push_back(std::move(top));
    for (std::size_t index=0;index<bottom.size();++index) {
        const auto a=bottom[index],b=bottom[(index+1)%bottom.size()];
        result.push_back({a,{a.x,container.top,a.z},{b.x,container.top,b.z},b});
    }
    return result;
}

struct ClippedPrism {
    Faces faces;
    Polygon surface;
};
ClippedPrism clipPrism(const Faces& original,Point normal,double offset) {
    ClippedPrism result;
    bool cut=false;
    for (const auto& face:original) {
        for (const auto point:face) cut|=glm::dot(normal,point)>offset+planeTolerance;
        auto clipped=clipPolygon(face,normal,offset,&result.surface);
        if (clipped.size()>=3) result.faces.push_back(std::move(clipped));
    }
    orderSection(result.surface,normal);
    // A coincident original face already closes an unclipped full prism.
    if (cut && result.surface.size()>=3) result.faces.push_back(result.surface);
    return result;
}

double volume(const Faces& faces) {
    double result=0;
    for (const auto& face:faces)
        for (std::size_t index=1;index+1<face.size();++index)
            result+=glm::dot(face[0],glm::cross(face[index],face[index+1]))/6;
    return std::abs(result);
}

Polygon openingIntersection(Polygon surface,const LiquidContainerConfig& container) {
    surface=clipPolygon(surface,{0,1,0},double(container.top)+container.rimHeight);
    surface=clipPolygon(surface,{0,-1,0},-double(container.top)+container.openingDepth);
    for (std::size_t index=0;index<container.opening.size() && !surface.empty();++index) {
        const glm::dvec2 a(container.opening[index]),b(container.opening[(index+1)%container.opening.size()]);
        const auto edge=b-a;
        // CCW footprint interior: cross(edge, point-a) >= 0.
        surface=clipPolygon(surface,{edge.y,0,-edge.x},edge.y*a.x-edge.x*a.y);
    }
    return surface;
}

void triangulate(const Faces& faces,std::vector<LiquidTriangle>& triangles) {
    for (const auto& face:faces) {
        for (std::size_t index=1;index+1<face.size();++index) {
            const auto cross=glm::cross(face[index]-face[0],face[index+1]-face[0]);
            const double area=glm::length(cross);
            if (area<1e-16) continue;
            triangles.push_back({glm::vec3(face[0]),glm::vec3(face[index]),glm::vec3(face[index+1]),glm::vec3(cross/area)});
        }
    }
}
} // namespace

LiquidGeometry liquidGeometry(const LiquidContainerConfig& container,float fillLitres,glm::quat rotation) {
    if (!std::isfinite(fillLitres) || fillLitres<0 || !std::isfinite(container.capacityLitres) ||
        container.capacityLitres<=0 || fillLitres>container.capacityLitres+1e-5f ||
        container.footprint.size()<3 || container.opening.size()<3 || container.top<=container.bottom ||
        !std::isfinite(glm::length(rotation)) || glm::length(rotation)<1e-6f)
        throw std::invalid_argument("Invalid liquid geometry input");
    LiquidGeometry result;
    const Point normal(glm::conjugate(glm::normalize(rotation))*glm::vec3(0,1,0));
    result.surfaceNormal=glm::vec3(normal);
    const auto original=prism(container);
    double low=std::numeric_limits<double>::infinity(),high=-low;
    for (const auto& face:original) for (const auto point:face) {
        const double height=glm::dot(normal,point);
        low=std::min(low,height); high=std::max(high,height);
    }
    if (fillLitres==0) { result.surfaceOffset=float(low); return result; }
    const double capacity=volume(original),target=std::min(double(fillLitres)/1000,capacity);
    double offset=high;
    if (target<capacity) {
        for (int iteration=0;iteration<48;++iteration) {
            offset=(low+high)*.5;
            if (volume(clipPrism(original,normal,offset).faces)<target) low=offset;
            else high=offset;
        }
        offset=(low+high)*.5;
    }
    auto clipped=clipPrism(original,normal,offset);
    result.surfaceOffset=float(offset);
    result.volumeLitres=volume(clipped.faces)*1000;
    triangulate(clipped.faces,result.triangles);
    const auto intersection=openingIntersection(std::move(clipped.surface),container);
    result.openingWet=!intersection.empty();
    if (result.openingWet) {
        Point point(0);
        for (const auto vertex:intersection) point+=vertex;
        result.pourPoint=glm::vec3(point/double(intersection.size()));
    }
    return result;
}
} // namespace viewer
